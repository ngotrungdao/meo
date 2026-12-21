#!/usr/bin/env python3
"""Verify native buffers, bounds checks, and allocation cleanup."""

import argparse
import json
import os
from pathlib import Path
import re
import sys
import tempfile

from test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command


FIXTURES = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    ar = find_archiver(cc) if os.name != "nt" else None
    data = json.loads((FIXTURES / "native_buffer_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="native-buffer-tests-") as directory:
        root = Path(directory)
        source, output = root / "program.vo4", root / "program.c"
        exe = source.with_suffix(".exe" if os.name == "nt" else "")
        header, provider = root / "api.h", root / "api.c"
        obj, archive, probe = root / "api.o", root / "api.a", root / "allocation.exe"
        direct_provider = root / "libapi.dylib" if sys.platform == "darwin" else archive

        def require(command, message):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{message}: {text}")
            return text

        def cc_command(arguments):
            require([cc, *arguments], "C compiler buffer fixture failed")

        def build_provider():
            if os.name == "nt":
                build_windows_coff_archive(compiler, provider, archive, root)
            else:
                cc_command(["-c", "-o", obj, provider])
                require([ar, "rcs", archive, obj], "Buffer fixture archive failed")
                if sys.platform == "darwin":
                    cc_command(["-dynamiclib", "-install_name", direct_provider,
                                "-o", direct_provider, provider])

        source.write_text(data["program"], encoding="utf-8")
        header.write_text(data["header"], encoding="utf-8")
        provider.write_text(data["provider"], encoding="utf-8")
        build_provider()
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source],
                "Buffer executable failed to build")
        text = require([exe], "Buffer executable failed")
        if text != data["expected"]:
            raise RuntimeError(f"Buffer executable returned unexpected output: {text}")
        require([compiler, "--emit-c", "--c-header", header, source, output], "Buffer C emission failed")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                         FIXTURES / "allocation_probe.c", archive])
        text = require([probe], "Buffer allocation probe failed")
        if text != data["expected"]:
            raise RuntimeError(f"Buffer allocation probe failed: {text}")
        for failure in range(1, 129):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == data["expected"]:
                break
            if status != 1 or not re.search(
                r"^VO4 (object allocation|native buffer allocation|exception storage|string allocation) failed$", text, re.MULTILINE
            ):
                raise RuntimeError(f"Buffer allocation failure {failure} was not cleaned up: {text}")
        else:
            raise RuntimeError("Buffer allocation failure sweep exceeded its limit")

        source.write_text("import std.console { print }; int64 const() { return 5; } void main() { print(const()); }", encoding="utf-8")
        require([compiler, source], "Contextual const identifier failed to compile")
        text = require([exe], "Contextual const identifier failed")
        if text != "5":
            raise RuntimeError(f"Contextual const identifier changed behavior: {text}")

        for case in data["cases"]:
            source.write_text(case["Source"], encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or case["Error"] not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected buffer rejection '{case['Error']}': {text}")

        for index, fault in enumerate(data["faults"], 1):
            source.write_text(f"import std.console {{ print }}; void main() {{ {fault['Code']} }}", encoding="utf-8")
            require([compiler, "--emit-c", source, output], "Buffer fault fixture failed to compile")
            fault_probe = root / f"fault-{index}.exe"
            if os.name == "nt":
                build_windows_executable(compiler, fault_probe, [FIXTURES / "allocation_probe.c"], root,
                                         include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
            else:
                cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", fault_probe,
                             FIXTURES / "allocation_probe.c"])
            status, text = run_command([fault_probe], root)
            if status != 1 or fault["Error"] not in text:
                raise RuntimeError(f"Expected buffer runtime failure '{fault['Error']}': {text}")
        source.write_text(
            "import std.console { print }; int64 sideEffect() { print(99); return 1; } void main() { NativeBuffer s_buffer = new NativeBuffer(1); s_buffer[1] = sideEffect(); }",
            encoding="utf-8"
        )
        require([compiler, source], "Buffer evaluation fixture failed to compile")
        status, text = run_command([exe], root)
        if status != 1 or "99" in text or "index out of bounds" not in text:
            raise RuntimeError(f"Buffer bounds check did not precede the value expression: {text}")
        for qualifier, header_qualifier, message in (
            ("", "const ", "Const buffer header mismatch was not rejected"),
            ("const ", "", "Mutable header for const buffer was not rejected"),
        ):
            source.write_text(
                f'extern "C" int64 native_fill({qualifier}nativebuffer v_data, int64 v_length); '
                "void main() { NativeBuffer s_buffer = new NativeBuffer(1); unsafe { native_fill(s_buffer, 1); } }",
                encoding="utf-8"
            )
            header.write_text(f"#include <stdint.h>\nint64_t native_fill({header_qualifier}void *, int64_t);\n",
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"{message}: {text}")

        # Typed byte-array borrows use the same owned buffer and never copy it.
        header.write_text(
            "#include <stdint.h>\n"
            "int64_t bytes(uint8_t *, const uint8_t *, void *, int64_t);\n"
            "int64_t empty(uint8_t [], const uint8_t *, int64_t);\n"
            "int64_t optional_bytes(uint8_t *, const uint8_t *);\n", encoding="utf-8")
        provider.write_text(
            '#include "api.h"\n'
            "int64_t bytes(uint8_t *a, const uint8_t *b, void *c, int64_t n) {\n"
            "  if (!a || a != b || a != c || n != 4 || a[0] != 7 || a[3] != 0) return -1;\n"
            "  a[3] = 123; return b[3];\n}\n"
            "int64_t empty(uint8_t *p, const uint8_t *q, int64_t n) "
            "{ return p != 0 && p == q && n == 0; }\n"
            "int64_t optional_bytes(uint8_t *p, const uint8_t *q) "
            "{ return !p && q != 0; }\n",
            encoding="utf-8")
        build_provider()
        declarations = "import std.console { print }; " + (
            'extern "C" int64 bytes(c_inout uint8[] v_a, c_in uint8[] v_b, '
            'nativebuffer v_c, int64 v_n);\n'
            'extern "C" int64 empty(c_inout uint8[] v_a, c_in uint8[] v_b, int64 v_n);\n'
            'extern "C" int64 optional_bytes(c_inout uint8[]? v_a, c_in uint8[]? v_b);\n'
        )
        source.write_text(
            declarations +
            'exception Problem { int64 v_code; }\n'
            'int64 throwing() { throw Problem(7); }\n'
            'export "C" int64 grow(NativeBuffer s_data) { s_data.resize(4); return s_data.count(); }\n'
            'void main() { NativeBuffer s_data = new NativeBuffer(1); s_data[0] = 7; '
            'unsafe { print(bytes(s_data, s_data, s_data, grow(s_data))); } '
            'print(s_data[3]); NativeBuffer s_empty = new NativeBuffer(0); '
            'unsafe { print(empty(s_empty, s_empty, 0)); } '
            'unsafe { print(optional_bytes(null, s_empty)); } '
            's_empty.resize(1); s_empty.resize(0); '
            'unsafe { print(empty(s_empty, s_empty, 0)); } '
            'try { unsafe { bytes(s_data, s_data, s_data, throwing()); } } '
            'catch (Problem v_problem) { print(v_problem.v_code); } }\n',
            encoding="utf-8")
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source],
                "Typed buffer executable build failed")
        expected = "123\n123\n1\n1\n1\n7"
        if require([exe], "Typed buffer executable failed") != expected:
            raise RuntimeError("Typed buffer executable returned unexpected output")
        require([compiler, "--emit-c", "--c-header", header, source, output],
                "Typed buffer emission failed")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                        FIXTURES / "allocation_probe.c", archive])
        if require([probe], "Typed buffer allocation probe failed") != expected:
            raise RuntimeError("Typed buffer returned unexpected output")
        for typed_failure in range(1, 129):
            status, text = run_command([probe, typed_failure], root)
            if status == 0 and text == expected:
                break
            if status != 1 or not re.search(
                r"^VO4 (object allocation|native buffer allocation|exception storage|string allocation) failed$", text, re.MULTILINE
            ):
                raise RuntimeError(f"Typed buffer allocation failure {typed_failure} was not cleaned up: {text}")
        else:
            raise RuntimeError("Typed buffer allocation failure sweep exceeded its limit")

        # Persistent C provider checks presence, identity, and alignment without
        # reading the uninitialized slot supplied for zero-length borrows.
        header.write_text((FIXTURES / "native_empty_arrays.h").read_text(encoding="utf-8"), encoding="utf-8")
        provider.write_text((FIXTURES / "native_empty_arrays.c").read_text(encoding="utf-8").replace(
            '"native_empty_arrays.h"', '"api.h"'), encoding="utf-8")
        build_provider()
        empty_types = (("uint8", "uint8", "bytes", "7"), ("int32", "int32", "ints", "-8"),
                       ("bool", "bool", "bools", "true"), ("c_int", "int64", "alias", "9"),
                       ("EmptyItem", "EmptyItem", "structs", "EmptyItem(42)"))
        empty_decl = 'import std.console { print }; extern "C" struct EmptyItem { int32 v_value as "value"; }\n' + "".join(
            f'extern "C" c_int empty_{name}(c_inout {native}[]? v_a, '
            f'c_in {native}[] v_b, c_in {native}[]? v_absent);\n'
            for native, _, name, _ in empty_types)
        empty_body = "".join(
            f'List<{stored}> s_{name} = new List<{stored}>(); '
            f'unsafe {{ print(empty_{name}(s_{name}, s_{name}, null)); }} '
            f'List<{stored}> s_reserved_{name} = new List<{stored}>(); '
            f's_reserved_{name}.reserve(4); '
            f'unsafe {{ print(empty_{name}(s_reserved_{name}, s_reserved_{name}, null)); }} '
            # clear must discard actual live elements, not just reserved storage.
            f's_reserved_{name}.add({value}); s_reserved_{name}.add({value}); '
            f's_reserved_{name}.clear(); '
            f'print(s_reserved_{name}.count() == 0 && s_reserved_{name}.capacity() == 0); '
            f'unsafe {{ print(empty_{name}(s_reserved_{name}, s_reserved_{name}, null)); }} '
            for _, stored, name, value in empty_types)
        source.write_text(empty_decl + 'void main() { ' + empty_body +
                          'NativeBuffer s_buffer = new NativeBuffer(0); '
                          'unsafe { print(empty_bytes(s_buffer, s_buffer, null)); } }', encoding="utf-8")
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source],
                "Empty array provider build failed")
        if require([exe], "Empty array provider failed") != "\n".join(["1", "1", "true", "1"] * 5 + ["1"]):
            raise RuntimeError("Empty array nullness, alignment, or aliasing failed")

        for decl, prototype in (
            ("c_inout uint8[]", "const uint8_t *"),
            ("c_in uint8[]", "uint8_t *"),
            ("c_inout uint8[]", "void *"),
            ("c_in uint8[]", "const int8_t *"),
            ("c_inout uint8[]", "uint16_t *"),
        ):
            source.write_text(f'extern "C" void bad({decl} v_a); void main() {{}}', encoding="utf-8")
            header.write_text(f"#include <stdint.h>\nvoid bad({prototype});\n", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"Typed buffer header mismatch accepted ({decl}, {prototype}): {text}")
        header.write_text("#include <stdint.h>\nvoid bad(uint8_t *);\n", encoding="utf-8")
        for body, error in (
            ('unsafe { bad(null); }', "requires a strong NativeBuffer local"),
            ('NativePtr v_p; unsafe { bad(v_p); }', "requires a strong NativeBuffer local"),
            ('NativeBuffer s_data = new NativeBuffer(1); bad(s_data);', "requires an unsafe block"),
        ):
            source.write_text('extern "C" void bad(c_inout uint8[] v_a); void main() { ' + body + ' }',
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"Typed buffer rejection missing '{error}': {text}")
        source.write_text('extern "C" void bad(c_inout string[] v_a); void main() {}', encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if status == 0 or "C pointer parameter requires a C struct or supported scalar type" not in text:
            raise RuntimeError(f"Unsupported typed buffer accepted: {text}")

        string_header = (FIXTURES / "native_string_arrays.h").read_text(encoding="utf-8")
        header.write_text(string_header, encoding="utf-8")
        provider.write_text((FIXTURES / "native_string_arrays.c").read_text(encoding="utf-8"),
                            encoding="utf-8")
        build_provider()
        strings = (FIXTURES / "native_string_arrays.vo4").read_text(encoding="utf-8")
        source.write_text(strings, encoding="utf-8")
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source],
                "Native string array build failed")
        if require([exe], "Native string array call failed") != "true":
            raise RuntimeError("Incorrect native string vector or UTF-8 views")

        def string_probe(program):
            source.write_text(program, encoding="utf-8")
            require([compiler, "--emit-c", "--c-header", header, source, output],
                    "String array emission failed")
            if os.name == "nt":
                build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive],
                                         root, include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
            else:
                cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                            FIXTURES / "allocation_probe.c", archive])

        string_probe(strings)
        for failure in range(1, 128):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == "true":
                break
            if status != 1 or not re.search(
                    r"^VO4 (object allocation|embedded list allocation|weak handle acquisition|"
                    r"exception storage|string allocation) failed$", text, re.MULTILINE):
                raise RuntimeError(f"Native string array allocation failure {failure}: {text}")
        else:
            raise RuntimeError("Native string array fault sweep exceeded its limit")
        string_probe(strings.replace('s_words.add("one");', 's_words.add(`${v_nul}`);'))
        status, text = run_command([probe], root)
        if status != 1 or text != "VO4 C string contains NUL":
            raise RuntimeError(f"Native string vector NUL rejection or cleanup failed: {text}")
        source.write_text(strings.replace("inspect_strings(s_words,", "inspect_strings(s_rows,"),
                          encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if not status or "matching embedded List<string>" not in text:
            raise RuntimeError(f"String vector rank mismatch accepted: {text}")
        source.write_text(strings, encoding="utf-8")
        for mismatch in (string_header.replace("const char *const *", "char **"),
                         string_header.replace("const unsigned char *data", "unsigned char *data")):
            header.write_text(mismatch, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if not status or "C header signature validation failed" not in text:
                raise RuntimeError(f"Native string array header mismatch accepted: {text}")
        print("PASS native string arrays, UTF-8 views and allocation cleanup", flush=True)

        # int32 lists borrow actual live int32_t slots, not a byte buffer.
        # Empty lists are present but the provider never dereferences them.
        header.write_text(
            "#include <stdint.h>\n"
            "int64_t ints(int32_t *, const int32_t *, int64_t);\n"
            "int64_t empty_ints(const int32_t *, int32_t *, int64_t);\n",
            encoding="utf-8")
        provider.write_text(
            '#include "api.h"\n'
            "int64_t ints(int32_t *a, const int32_t *b, int64_t n) {\n"
            "  if (!a || a != b || n != 3 || a[0] != -8 || a[1] != 7 || a[2] != 9) return -1;\n"
            "  a[0] = INT32_MIN; a[2] = INT32_MAX;\n"
            "  return b[0] == INT32_MIN && b[2] == INT32_MAX;\n}\n"
            "int64_t empty_ints(const int32_t *a, int32_t *b, int64_t n) "
            "{ return n == 0 && a && a == b; }\n",
            encoding="utf-8")
        build_provider()
        declarations = "import std.console { print }; " + (
            'extern "C" int64 ints(c_inout int32[] v_a, c_in int32[] v_b, int64 v_n);\n'
            'extern "C" int64 empty_ints(c_in int32[] v_a, c_inout int32[] v_b, int64 v_n);\n'
        )
        source.write_text(
            declarations +
            'exception Problem { int64 v_code; }\n'
            'int64 throwing() { throw Problem(7); }\n'
            'int64 grow(List<int32> w_data) { w_data?.reserve(128); w_data?.add(9); return 3; }\n'
            'int64 reserve_late(List<int32> w_data) { w_data?.reserve(256); return 3; }\n'
            'void main() { List<int32> s_data = new List<int32>(); '
            's_data.add(7); s_data.insertAt(0, -8); '
            'unsafe { print(ints(s_data, s_data, grow(s_data))); } '
            'print(s_data[0]); print(s_data[2]); '
            'List<int32> s_empty = new List<int32>(); '
            'unsafe { print(empty_ints(s_empty, s_empty, 0)); } '
            's_empty.reserve(4); unsafe { print(empty_ints(s_empty, s_empty, 0)); } '
            'try { unsafe { ints(s_data, s_data, throwing()); } } '
            'catch (Problem v_problem) { print(v_problem.v_code); } '
            # Reserve is nonstructural even with an active iterator. A later
            # argument relocates the list before the native pointers are taken.
            's_data[0] = -8; s_data[2] = 9; int64 v_seen = 0; int64 v_sum = 0; '
            'for (int32 v_item in s_data) { '
            'if (v_seen == 0) { unsafe { print(ints(s_data, s_data, reserve_late(s_data))); } } '
            'v_seen = v_seen + 1; v_sum = v_sum + v_item.toInt64(); } '
            'print(v_seen == 3 && v_sum == 2147483646 && '
            's_data.capacity() == 256 && s_data[2] == 2147483647); }\n',
            encoding="utf-8")
        expected = "1\n-2147483648\n2147483647\n1\n1\n7\n1\ntrue"
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source],
                "Int32 array executable build failed")
        if require([exe], "Int32 array executable failed") != expected:
            raise RuntimeError("Int32 array executable returned unexpected output")
        require([compiler, "--emit-c", "--c-header", header, source, output],
                "Int32 array emission failed")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                        FIXTURES / "allocation_probe.c", archive])
        if require([probe], "Int32 array allocation probe failed") != expected:
            raise RuntimeError("Int32 array allocation probe returned unexpected output")
        for array_failure in range(1, 257):
            status, text = run_command([probe, array_failure], root)
            if status == 0 and text == expected:
                break
            if status != 1 or not re.search(
                r"^VO4 (object allocation|embedded list allocation|weak handle acquisition|exception storage|string allocation) failed$",
                text, re.MULTILINE
            ):
                raise RuntimeError(f"Int32 array allocation failure {array_failure} was not cleaned up: {text}")
        else:
            raise RuntimeError("Int32 array allocation failure sweep exceeded its limit")
        # Late reserve must not disable the existing structural-mutation guard.
        source.write_text(
            declarations +
            'int64 grow(List<int32> w_data) { w_data?.reserve(128); w_data?.add(9); return 3; }\n'
            'void main() { List<int32> s_data = new List<int32>(); s_data.add(-8); s_data.add(7); '
            'for (int32 v_item in s_data) { '
            'unsafe { print(ints(s_data, s_data, grow(s_data))); } } }\n',
            encoding="utf-8")
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source],
                "Late-reserve iterator invariant fixture failed to build")
        status, text = run_command([exe], root)
        if status != 1 or text != "VO4 cannot structurally modify a list during iteration":
            raise RuntimeError(f"Late reserve bypassed the list iterator mutation guard: {text}")
        for decl, prototype in (
            ("c_inout int32[]", "const int32_t *"),
            ("c_in int32[]", "int32_t *"),
            ("c_inout int32[]", "void *"),
            ("c_in int32[]", "const uint32_t *"),
            ("c_inout int32[]", "int64_t *"),
        ):
            source.write_text(f'extern "C" void bad({decl} v_a); void main() {{}}', encoding="utf-8")
            header.write_text(f"#include <stdint.h>\nvoid bad({prototype});\n", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"Int32 array header mismatch accepted ({decl}, {prototype}): {text}")
        header.write_text("#include <stdint.h>\nvoid bad(int32_t *);\n", encoding="utf-8")
        for body, error in (
            ('unsafe { bad(null); }', "requires a strong List<int32> local"),
            ('List<int64> s_data = new List<int64>(); unsafe { bad(s_data); }',
             "requires a strong List<int32> local"),
            ('List<int32?> s_data = new List<int32?>(); unsafe { bad(s_data); }',
             "requires a strong List<int32> local"),
            ('List<int32> s_data = new List<int32>(); List<int32> w_data = s_data; unsafe { bad(w_data); }',
             "requires a strong List<int32> local"),
            ('unsafe { bad(new List<int32>()); }', "requires a strong List<int32> local"),
            ('List<int32> s_data = new List<int32>(); bad(s_data);', "requires an unsafe block"),
        ):
            source.write_text('extern "C" void bad(c_inout int32[] v_a); void main() { ' + body + ' }',
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"Int32 array rejection missing '{error}': {text}")
        for body in (
            'NativePtr v_p; unsafe { bad(v_p); }',
            'List<int32> s_data = new List<int32>(); List<int32> w_data = s_data; unsafe { bad(w_data); }',
            'unsafe { bad(new List<int32>()); }',
        ):
            source.write_text('extern "C" void bad(c_inout int32[]? v_a); void main() { ' + body + ' }',
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "requires a strong List<int32> local" not in text:
                raise RuntimeError(f"Optional array accepted invalid local: {text}")

        # All scalar List slot types are emitted as these exact C types, not
        # merely equal-sized C types. Exercise all of them in one executable.
        types = (
            ("int8", "int8_t", "INT8_MIN", "INT8_MAX"),
            ("int16", "int16_t", "INT16_MIN", "INT16_MAX"),
            ("int32", "int32_t", "INT32_MIN", "INT32_MAX"),
            ("int64", "int64_t", "INT64_MIN", "INT64_MAX"),
            ("uint8", "uint8_t", "0", "UINT8_MAX"),
            ("uint16", "uint16_t", "0", "UINT16_MAX"),
            ("uint32", "uint32_t", "0", "UINT32_MAX"),
            ("uint64", "uint64_t", "0", "UINT64_MAX"),
            ("float32", "float", "-123.5f", "0.375f"),
            ("float64", "double", "-123.5", "0.375"),
        )
        header.write_text("#include <stdint.h>\n" + "".join(
            f"int array_{vo}({c} *, const {c} *, int64_t); "
            f"int null_{vo}({c} *, const {c} *);\n" for vo, c, _, _ in types),
            encoding="utf-8")
        provider.write_text('#include "api.h"\n' + "".join(
            f"int array_{vo}({c} *a, const {c} *b, int64_t n) {{ "
            f"if (!a || a != b) return -1; if (!n) return 1; "
            f"if (!a || n != 2 || a[0] != 1 || a[1] != 2) return -2; "
            f"a[0] = {low}; a[1] = {high}; "
            f"return b[0] == {low} && b[1] == {high}; }}\n"
            f"int null_{vo}({c} *a, const {c} *b) {{ return !a ? (b ? 2 : 1) : 0; }}\n"
            for vo, c, low, high in types), encoding="utf-8")
        declarations = "import std.console { print }; " + "".join(
            f'extern "C" c_int array_{vo}(c_inout {vo}[]? v_a, c_in {vo}[] v_b, int64 v_n);\n'
            f'extern "C" c_int null_{vo}(c_inout {vo}[]? v_a, c_in {vo}[]? v_b);\n'
            for vo, _, _, _ in types)
        growers = "".join(
            f'int64 grow_{vo}(List<{vo}> w_data) '
            '{ w_data?.reserve(128); w_data?.add(2); return 2; }\n'
            for vo, _, _, _ in types)
        program = "".join(
            f'List<{vo}> s_{vo} = new List<{vo}>(); '
            f'unsafe {{ print(null_{vo}(null, null)); }} '
            f'unsafe {{ print(null_{vo}(null, s_{vo})); }} '
            f'unsafe {{ print(array_{vo}(s_{vo}, s_{vo}, 0)); }} '
            f's_{vo}.reserve(4); unsafe {{ print(array_{vo}(s_{vo}, s_{vo}, 0)); }} '
            f's_{vo}.clear(); unsafe {{ print(array_{vo}(s_{vo}, s_{vo}, 0)); }} '
            f's_{vo}.add(1); '
            f'unsafe {{ print(array_{vo}(s_{vo}, s_{vo}, grow_{vo}(s_{vo}))); }} '
            for vo, _, _, _ in types)
        # Read back through Vo4 and compare with values provided separately by C,
        # avoiding host-language literal limitations at uint64/int64 boundaries.
        header.write_text(header.read_text(encoding="utf-8") + "".join(
            f"{c} low_{vo}(void); {c} high_{vo}(void);\n" for vo, c, _, _ in types), encoding="utf-8")
        provider.write_text(provider.read_text(encoding="utf-8") + "".join(
            f"{c} low_{vo}(void) {{ return {low}; }} {c} high_{vo}(void) {{ return {high}; }}\n"
            for vo, c, low, high in types), encoding="utf-8")
        build_provider()
        declarations += "".join(
            f'extern "C" {vo} low_{vo}(); extern "C" {vo} high_{vo}();\n'
            for vo, _, _, _ in types)
        checks = "".join(
            f'unsafe {{ print(s_{vo}[0] == low_{vo}()); print(s_{vo}[1] == high_{vo}()); }} '
            for vo, _, _, _ in types)
        source.write_text(
            declarations + growers + 'exception ArrayProblem { int64 v_code; } '
            'int64 array_throw() { throw ArrayProblem(7); } '
            "void main() { " + program + checks +
            'try { unsafe { array_int16(s_int16, s_int16, array_throw()); } } '
            'catch (ArrayProblem v_problem) { print(v_problem.v_code); } }', encoding="utf-8")
        expected = "\n".join(["1", "2", "1", "1", "1", "1"] * len(types) + ["true"] * (len(types) * 2) + ["7"])
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source],
                "Scalar array executable build failed")
        text = require([exe], "Scalar array executable failed")
        if text != expected:
            raise RuntimeError(f"Scalar array roundtrip failed: {text}")
        require([compiler, "--emit-c", "--c-header", header, source, output],
                "Scalar array emission failed")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                        FIXTURES / "allocation_probe.c", archive])
        if require([probe], "Scalar array allocation probe failed") != expected:
            raise RuntimeError("Scalar array allocation probe returned unexpected output")
        for scalar_failure in range(1, 512):
            status, text = run_command([probe, scalar_failure], root)
            if status == 0 and text == expected:
                break
            if status != 1 or not re.search(
                r"^VO4 (object allocation|embedded list allocation|weak handle acquisition|exception storage|string allocation) failed$",
                text, re.MULTILINE
            ):
                raise RuntimeError(f"Scalar array allocation failure {scalar_failure} was not cleaned up: {text}")
        else:
            raise RuntimeError("Scalar array allocation failure sweep exceeded its limit")
        # Staged representations must use exact native C types, share pointers
        # for aliases, and copy values back into the corresponding Vo4 slots.
        staged = (
            ("bool", "_Bool", "bool", "0", "1"),
            ("c_int", "int", "int64", "INT_MIN", "INT_MAX"),
            ("c_size_t", "size_t", "uint64", "0", "SIZE_MAX"),
            ("c_long", "long", "int64", "LONG_MIN", "LONG_MAX"),
            ("c_unsigned_long", "unsigned long", "uint64", "0", "ULONG_MAX"),
            ("c_ptrdiff_t", "ptrdiff_t", "int64", "PTRDIFF_MIN", "PTRDIFF_MAX"),
            ("c_intptr_t", "intptr_t", "int64", "INTPTR_MIN", "INTPTR_MAX"),
            ("c_uintptr_t", "uintptr_t", "uint64", "0", "UINTPTR_MAX"),
            ("c_char", "char", "int64", "CHAR_MIN", "CHAR_MAX"),
            ("c_signed_char", "signed char", "int64", "SCHAR_MIN", "SCHAR_MAX"),
            ("c_unsigned_char", "unsigned char", "uint64", "0", "UCHAR_MAX"),
            ("c_short", "short", "int64", "SHRT_MIN", "SHRT_MAX"),
            ("c_unsigned_short", "unsigned short", "uint64", "0", "USHRT_MAX"),
            ("c_unsigned_int", "unsigned int", "uint64", "0", "UINT_MAX"),
            ("c_long_long", "long long", "int64", "LLONG_MIN", "LLONG_MAX"),
            ("c_unsigned_long_long", "unsigned long long", "uint64", "0", "ULLONG_MAX"),
            ("c_intmax_t", "intmax_t", "int64", "INTMAX_MIN", "INTMAX_MAX"),
            ("c_uintmax_t", "uintmax_t", "uint64", "0", "UINTMAX_MAX"),
        )
        includes = "#include <stdint.h>\n#include <stddef.h>\n#include <limits.h>\n"
        header.write_text(includes + "".join(
            f"int staged_{vo}({c} *, const {c} *, int64_t); "
            f"int null_staged_{vo}({c} *, const {c} *); "
            f"{c} lo_{vo}(void); {c} hi_{vo}(void);\n"
            for vo, c, _, _, _ in staged) +
            "int two(int *, int *); uint32_t invalid_result(int *);\n"
            "void *bad_factory(int *, uint32_t *); void release_factory(void *);\n", encoding="utf-8")
        provider.write_text('#include "api.h"\n#include <stdio.h>\n' + "".join(
            f"int staged_{vo}({c} *a, const {c} *b, int64_t n) {{ "
            f"if (!a || a != b) return -1; if (!n) return 1; "
            f"if (!a || n != 2 || a[0] != 1 || a[1] != 0) return -2; "
            f"a[0] = {low}; a[1] = {high}; return b[0] == {low} && b[1] == {high}; }}\n"
            f"{c} lo_{vo}(void) {{ return {low}; }} {c} hi_{vo}(void) {{ return {high}; }}\n"
            f"int null_staged_{vo}({c} *a, const {c} *b) {{ return !a ? (b ? 2 : 1) : 0; }}\n"
            for vo, c, _, low, high in staged) +
            "int two(int *a, int *b) { a[0] = 4; b[0] = 5; return 1; }\n"
            "uint32_t invalid_result(int *a) { a[0] = 8; return 0x110000; }\n"
            "void *bad_factory(int *a, uint32_t *b) { static int handle; "
            "a[0] = 8; b[0] = 0x110000; return &handle; }\n"
            "void release_factory(void *p) { if (p) puts(\"released\"); }\n", encoding="utf-8")
        build_provider()
        declarations = "import std.console { print }; " + "".join(
            f'extern "C" c_int staged_{vo}(c_inout {vo}[]? v_a, c_in {vo}[] v_b, int64 v_n); '
            f'extern "C" c_int null_staged_{vo}(c_inout {vo}[]? v_a, c_in {vo}[]? v_b); '
            f'extern "C" {vo} lo_{vo}(); extern "C" {vo} hi_{vo}();\n'
            for vo, _, _, _, _ in staged) + \
            'extern "C" c_int two(c_inout c_int[] v_a, c_inout c_int[]? v_b); '
        growers = "".join(
            f'int64 grow_staged_{vo}(List<{stored}> w_data) '
            f'{{ w_data?.reserve(128); w_data?.add({"false" if stored == "bool" else "0"}); return 2; }}\n'
            for vo, _, stored, _, _ in staged)
        program = "".join(
            f'List<{stored}> s_{vo} = new List<{stored}>(); '
            f'unsafe {{ print(null_staged_{vo}(null, null)); }} '
            f'unsafe {{ print(null_staged_{vo}(null, s_{vo})); }} '
            f'unsafe {{ print(staged_{vo}(s_{vo}, s_{vo}, 0)); }} '
            f's_{vo}.reserve(4); unsafe {{ print(staged_{vo}(s_{vo}, s_{vo}, 0)); }} '
            f's_{vo}.clear(); unsafe {{ print(staged_{vo}(s_{vo}, s_{vo}, 0)); }} '
            f's_{vo}.add({"true" if stored == "bool" else "1"}); '
            f'unsafe {{ print(staged_{vo}(s_{vo}, s_{vo}, grow_staged_{vo}(s_{vo}))); '
            f'print(s_{vo}[0] == lo_{vo}()); print(s_{vo}[1] == hi_{vo}()); }} '
            for vo, _, stored, _, _ in staged)
        source.write_text(declarations + growers +
                          'exception StagedProblem { int64 v_code; } '
                          'int64 staged_throw() { throw StagedProblem(7); } '
                          'void main() { ' + program +
                          'unsafe { print(two(s_c_int, s_c_int)); } print(s_c_int[0]); '
                          'List<int64> s_extra = new List<int64>(); s_extra.add(2); '
                          'unsafe { print(two(s_c_int, s_extra)); } print(s_c_int[0]); print(s_extra[0]); '
                          'try { unsafe { staged_c_int(s_c_int, s_c_int, staged_throw()); } } '
                          'catch (StagedProblem v_problem) { print(v_problem.v_code); } }', encoding="utf-8")
        expected = "\n".join(["1", "2", "1", "1", "1", "1", "true", "true"] * len(staged) +
                             ["1", "5", "1", "4", "5", "7"])
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source],
                "Staged array executable build failed")
        text = require([exe], "Staged array executable failed")
        if text != expected:
            raise RuntimeError(f"Staged array roundtrip failed: {text}")
        require([compiler, "--emit-c", "--c-header", header, source, output], "Staged array emission failed")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                        FIXTURES / "allocation_probe.c", archive])
        if require([probe], "Staged array allocation probe failed") != expected:
            raise RuntimeError("Staged array allocation probe returned unexpected output")
        for staged_failure in range(1, 512):
            status, text = run_command([probe, staged_failure], root)
            if status == 0 and text == expected:
                break
            if status != 1 or not re.search(
                r"^VO4 (object allocation|embedded list allocation|native array allocation|weak handle acquisition|exception storage|string allocation) failed$",
                text, re.MULTILINE
            ):
                raise RuntimeError(f"Staged array allocation failure {staged_failure} was not cleaned up: {text}")
        else:
            raise RuntimeError("Staged array allocation failure sweep exceeded its limit")
        for declaration, values, error in (
            ("c_signed_char", "-129", "c_signed_char argument out of range"),
            ("c_signed_char", "128", "c_signed_char argument out of range"),
            ("c_unsigned_char", "256", "c_unsigned_char argument out of range"),
        ):
            stored = "uint64" if declaration == "c_unsigned_char" else "int64"
            source.write_text(
                f'extern "C" c_int staged_{declaration}(c_inout {declaration}[] v_a, '
                f'c_in {declaration}[] v_b, int64 v_n); '
                f'void main() {{ List<{stored}> s_data = new List<{stored}>(); s_data.add({values}); '
                f'unsafe {{ staged_{declaration}(s_data, s_data, 1); }} }}', encoding="utf-8")
            require([compiler, "--emit-c", "--c-header", header, source, output], "Range fixture emission failed")
            if os.name == "nt":
                build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                         include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
            else:
                cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                            FIXTURES / "allocation_probe.c", archive])
            status, text = run_command([probe], root)
            if status != 1 or error not in text:
                raise RuntimeError(f"Staged input range failure missing ({declaration}): {text}")
        source.write_text(
            'extern "C" char4 invalid_result(c_inout c_int[] v_a); '
            'void main() { List<int64> s_data = new List<int64>(); s_data.add(1); '
            'unsafe { invalid_result(s_data); } }', encoding="utf-8")
        require([compiler, "--emit-c", "--c-header", header, source, output], "Invalid result emission failed")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                        FIXTURES / "allocation_probe.c", archive])
        status, text = run_command([probe], root)
        if status != 1 or "invalid Unicode scalar" not in text:
            raise RuntimeError(f"Invalid native result did not clean up staged storage: {text}")
        source.write_text(
            'extern "C" NativePtr bad_factory(c_inout c_int[] v_a, c_inout char4[] v_b); '
            'extern "C" void release_factory(NativePtr v_p); '
            "void main() { List<int64> s_a = new List<int64>(); s_a.add(1); "
            "List<char4> s_b = new List<char4>(); s_b.add('A'); "
            "unsafe { NativeResource s_resource = new NativeResource(bad_factory(s_a, s_b), release_factory); } }",
            encoding="utf-8")
        require([compiler, "--emit-c", "--c-header", header, source, output], "Factory failure emission failed")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                        FIXTURES / "allocation_probe.c", archive])
        status, text = run_command([probe], root)
        if status != 1 or "invalid Unicode scalar" not in text or "released" not in text:
            raise RuntimeError(f"Invalid factory output did not release its resource and staging: {text}")
        for vo, c, stored, _, _ in staged:
            for declaration, prototype in ((f"c_in {vo}[]?", f"{c} *"),
                                           (f"c_inout {vo}[]?", f"const {c} *"),
                                           (f"c_inout {vo}[]?", "void *"),
                                           (f"c_inout {vo}[]?", "float *")):
                source.write_text(f'extern "C" void bad({declaration} v_a); void main() {{}}', encoding="utf-8")
                header.write_text(includes + f"void bad({prototype});\n", encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
                if status == 0 or "C header signature validation failed" not in text:
                    raise RuntimeError(f"Staged array header mismatch accepted ({declaration}, {prototype}): {text}")
            wrong = "bool" if stored != "bool" else "int64"
            source.write_text(
                f'extern "C" void bad(c_inout {vo}[] v_a); void main() {{ '
                f'List<{wrong}> s_x = new List<{wrong}>(); unsafe {{ bad(s_x); }} }}',
                encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root)
            if status == 0 or f"strong List<{stored}> local" not in text:
                raise RuntimeError(f"Wrong List type accepted for {vo}: {text}")
        for other in ("int64", "c_long"):
            source.write_text(f'extern "C" void bad(c_in c_int[] v_a, c_inout {other}[] v_b); '
                              'void main() { List<int64> s_x = new List<int64>(); unsafe { bad(s_x, s_x); } }',
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root)
            if status == 0 or "identical native element types" not in text:
                raise RuntimeError(f"Incompatible array alias accepted: {text}")
        for vo, c, _, _ in types:
            for declaration, prototype in ((f"c_in {vo}[]?", f"{c} *"),
                                           (f"c_inout {vo}[]?", f"const {c} *"),
                                           (f"c_inout {vo}[]?", "void *"),
                                           (f"c_inout {vo}[]?", "float *" if c != "float" else "double *")):
                source.write_text(f'extern "C" void bad({declaration} v_a); void main() {{}}', encoding="utf-8")
                header.write_text(f"#include <stdint.h>\nvoid bad({prototype});\n", encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
                if status == 0 or "C header signature validation failed" not in text:
                    raise RuntimeError(f"Scalar array header mismatch accepted ({declaration}, {prototype}): {text}")
            wrong = "int8" if vo != "int8" else "uint8"
            source.write_text(
                f'extern "C" void bad(c_inout {vo}[] v_a); void main() {{ '
                f'List<{wrong}> s_wrong = new List<{wrong}>(); unsafe {{ bad(s_wrong); }} }}',
                encoding="utf-8")
            header.write_text(f"#include <stdint.h>\nvoid bad({c} *);\n", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or f"strong List<{vo}> local" not in text:
                raise RuntimeError(f"Wrong List type accepted for {vo}: {text}")
        for element in ("string",):
            source.write_text(f'extern "C" void bad(c_inout {element}[] v_a); void main() {{}}', encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root)
            if status == 0 or "C pointer parameter requires a C struct or supported scalar type" not in text:
                raise RuntimeError(f"Unsupported array type {element} accepted: {text}")
        source.write_text('extern "C" void bad(c_in int16?[] v_a); void main() {}', encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", source, output], root)
        if status == 0 or "C array pointer parameter cannot be nullable" not in text:
            raise RuntimeError(f"Nullable array declaration accepted: {text}")
        print(f"PASS native buffers (including {failure - 1}, {typed_failure - 1}, "
              f"{array_failure - 1}, {scalar_failure - 1}, and {staged_failure - 1} allocation failures)")


if __name__ == "__main__":
    main()
