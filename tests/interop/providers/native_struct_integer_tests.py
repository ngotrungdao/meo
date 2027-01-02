#!/usr/bin/env python3
"""Verify fixed-width and bool C struct fields with real aliased storage."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import subprocess
import tempfile

from tests.interop.providers.native_integer_tests import WIDTHS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    fields = "".join(f'    {vo} field{vo} as "{vo}_field";\n' for vo, _, _, _ in WIDTHS)
    declarations = "import std.console { print }; " + ('extern "C" struct Numbers {\n' + fields + '}\n'
                    'extern "C" c_int check(c_in Numbers valueData, bool high);\n'
                    'extern "C" c_int mutate(c_inout Numbers valueData, c_in Numbers aliasValue);\n')
    members = "".join(f"    {c} {vo}_field;\n" for vo, c, _, _ in WIDTHS)
    header = ("#include <stdint.h>\nstruct Numbers {\n" + members + "};\n"
              "int check(const struct Numbers *, _Bool);\n"
              "int mutate(struct Numbers *, const struct Numbers *);\n")
    lows = ("INT8_MIN", "INT16_MIN", "INT32_MIN", "INT64_MIN",
            "0", "0", "0", "0", "0")
    highs = ("INT8_MAX", "INT16_MAX", "INT32_MAX", "INT64_MAX",
             "UINT8_MAX", "UINT16_MAX", "UINT32_MAX", "UINT64_MAX", "1")
    conditions = " && ".join(
        f"p->{vo}_field == (high ? {hi} : {lo})"
        for (vo, _, _, _), lo, hi in zip(WIDTHS, lows, highs))
    assignments = "".join(f"    p->{vo}_field = {hi};\n"
                          for (vo, _, _, _), hi in zip(WIDTHS, highs))
    provider = ('#include "api.h"\n'
                f'int check(const struct Numbers *p, _Bool high) {{ return {conditions}; }}\n'
                'int mutate(struct Numbers *p, const struct Numbers *alias) {\n'
                + assignments + '    return check(alias, 1);\n}\n')
    low_args = ", ".join(low for _, _, low, _ in WIDTHS)
    high_args = ", ".join(high for _, _, _, high in WIDTHS)
    field_checks = "".join(f'    print(valueData.field{vo} == {high});\n'
                           for vo, _, _, high in WIDTHS)
    field_writes = "".join(f'    valueData.field{vo} = {low};\n'
                           for vo, _, low, _ in WIDTHS)
    high_writes = "".join(f'    valueData.field{vo} = {high};\n'
                          for vo, _, _, high in WIDTHS)
    program = (declarations + 'void main() {\n'
               f'    Numbers valueData = Numbers({low_args});\n'
               '    unsafe { print(check(valueData, false)); print(mutate(valueData, valueData)); }\n'
               + field_checks
               + f'    print(valueData == Numbers({high_args}));\n'
               + field_writes
               + '    unsafe { print(check(valueData, false)); }\n'
               + high_writes
               + '    unsafe { print(check(valueData, true)); }\n'
               + '    Numbers defaultValue; print(defaultValue.boolValue == false);\n}\n')

    with tempfile.TemporaryDirectory(prefix="meo-native-struct-integers-") as directory:
        root = Path(directory)
        source, api, generated = root / "program.meo", root / "api.h", root / "program.c"
        c_source, executable = root / "provider.c", root / ("program.exe" if os.name == "nt" else "program")
        temp = root / "tmp"
        temp.mkdir()
        env = dict(os.environ, TMP=str(temp), TEMP=str(temp), TMPDIR=str(temp))

        def run(*command, success=True, contains=None):
            result = subprocess.run([str(x) for x in command], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != (0 if success else 1) or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if list(temp.iterdir()):
                raise RuntimeError(f"temporary files left behind: {list(temp.iterdir())}")
            return result.stdout

        source.write_text(program, encoding="utf-8")
        api.write_text(header, encoding="utf-8")
        c_source.write_text(provider, encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", api, source, generated]
        run(*command)
        flags = []
        if os.name == "nt":
            cc = compiler.parent / "llvm" / "bin" / "clang.exe"
            flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                     f"--sysroot={compiler.parent / 'mingw'}",
                     f"--ld-path={compiler.parent / 'llvm' / 'bin' / 'ld.lld.exe'}",
                     "-rtlib=libgcc", "-static"]
        run(cc, *flags, "-std=c99", "-I", root, "-o", executable, generated, c_source,
            *([] if os.name == "nt" else ["-lm"]))
        expected = ["1", "1"] + ["true"] * len(WIDTHS) + ["true", "1", "1", "true"]
        if run(executable).splitlines() != expected:
            raise RuntimeError("native field boundaries, aliasing, or mutation failed")

        # Keep an owner live across scalar field construction, writes, and the
        # native call; a second buffer exercises cleanup after those operations.
        source.write_text(
            declarations + "void main() { own NativeBuffer before = new NativeBuffer(3); "
            + f"Numbers valueData = Numbers({low_args}); "
            + high_writes
            + "unsafe { print(check(valueData, true)); } "
            + "own NativeBuffer afterOwner = new NativeBuffer(3); }\n", encoding="utf-8")
        run(*command)
        probe = root / ("probe.exe" if os.name == "nt" else "probe")
        run(cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", probe,
            TESTS / "memory/allocations/providers/allocation_probe.c", c_source,
            *([] if os.name == "nt" else ["-lm"]))
        if run(probe).splitlines() != ["1"]:
            raise RuntimeError("native struct allocation probe produced the wrong result")
        failed_after_call = False
        for failure in range(1, 65):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode == 0:
                if failure <= 3 or not failed_after_call or result.stdout.splitlines() != ["1"]:
                    raise RuntimeError(f"native struct allocation sweep missed failures: {text}")
                break
            if result.returncode != 1 or not re.search(r"MEO .*allocation failed", text, re.IGNORECASE):
                raise RuntimeError(f"native struct allocation failure {failure} leaked or failed: {text}")
            if result.stdout.splitlines() == ["1"]:
                failed_after_call = True
        else:
            raise RuntimeError("native struct allocation sweep exceeded its limit")
        source.write_text(program, encoding="utf-8")

        invalid_headers = [
            header.replace(f"    {c} {vo}_field;", f"    {replacement} {vo}_field;")
            for vo, c, replacement in (
                ("int8", "int8_t", "uint8_t"), ("int16", "int16_t", "uint16_t"),
                ("int32", "int32_t", "uint32_t"), ("int64", "int64_t", "uint64_t"),
                ("uint8", "uint8_t", "int8_t"), ("uint16", "uint16_t", "int16_t"),
                ("uint32", "uint32_t", "int32_t"), ("uint64", "uint64_t", "int64_t"),
                ("bool", "_Bool", "uint8_t"))
        ]
        invalid_headers += [
            header.replace("int8_t int8_field;", "int8_t missing_field;"),
            header.replace("    int8_t int8_field;\n    int16_t int16_field;",
                           "    int16_t int16_field;\n    int8_t int8_field;"),
            header.replace("struct Numbers {", "struct __attribute__((packed)) Numbers {"),
        ]
        for invalid in invalid_headers:
            api.write_text(invalid, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(*command, success=False, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("invalid header modified output")
        run(compiler, "--emit-c", "--c-header", root / "missing.h", source, generated,
            success=False, contains="could not read supplied C header")
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("missing header modified output")
        api.write_text(header, encoding="utf-8")
        invalid_fields = [(vo + "?", "cannot be nullable") for vo, _, _, _ in WIDTHS if vo != "int64"]
        invalid_fields += [("c_int?", "cannot be nullable"), ("char4?", "cannot be nullable"),
                           ("text", "C struct fields must be"), ("NativePtr?", "cannot be nullable")]
        for field, diagnostic in invalid_fields:
            source.write_text(f'extern "C" struct Bad {{ {field} badValue as "bad"; }} void main() {{}}',
                              encoding="utf-8")
            run(*command, success=False, contains=diagnostic)

        invalid_values = (
            ("int8", "128", "int8 literal is out of range"),
            ("int16", "-32769", "int16 literal is out of range"),
            ("int32", "2147483648", "int32 literal is out of range"),
            ("uint8", "256", "uint8 literal is out of range"),
            ("uint16", "-1", "uint16 literal is out of range"),
            ("uint32", "4294967296", "uint32 literal is out of range"),
            ("uint64", "-1", "uint64 literal is out of range"),
        )
        invalid_values += tuple(
            (vo, "0" if vo == "bool" else "false",
             f"expected {vo}, got {'int64' if vo == 'bool' else 'bool'}")
            for vo, _, _, _ in WIDTHS if vo != "int64")
        for vo, value, diagnostic in invalid_values:
            args = [low for _, _, low, _ in WIDTHS]
            args[next(i for i, width in enumerate(WIDTHS) if width[0] == vo)] = value
            for statement in (
                f"Numbers valueData = Numbers({', '.join(args)});",
                f"Numbers valueData = Numbers({low_args}); valueData.field{vo} = {value};",
            ):
                source.write_text(declarations + f"void main() {{ {statement} }}", encoding="utf-8")
                run(*command, success=False, contains=diagnostic)
        for vo in ("uint64", "bool"):
            args = [low for _, _, low, _ in WIDTHS]
            args[next(i for i, width in enumerate(WIDTHS) if width[0] == vo)] = "badValue"
            for statement in (
                f"Numbers valueData = Numbers({', '.join(args)});",
                f"Numbers valueData = Numbers({low_args}); valueData.field{vo} = badValue;",
            ):
                source.write_text(declarations + f"void main() {{ {vo}? badValue = null; {statement} }}",
                                  encoding="utf-8")
                run(*command, success=False, contains=f"expected non-null {vo}")
        print("PASS native fixed-width and bool struct fields")


if __name__ == "__main__":
    main()
