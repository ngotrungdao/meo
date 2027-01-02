#!/usr/bin/env python3
"""Exercise target-native C integer aliases in header-backed struct fields."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import re
import subprocess
import tempfile


ALIASES = (
    ("c_char", "char", "CHAR_MIN", "CHAR_MAX", True),
    ("c_signed_char", "signed char", "SCHAR_MIN", "SCHAR_MAX", True),
    ("c_unsigned_char", "unsigned char", "0", "UCHAR_MAX", False),
    ("c_short", "short", "SHRT_MIN", "SHRT_MAX", True),
    ("c_unsigned_short", "unsigned short", "0", "USHRT_MAX", False),
    ("c_int", "int", "INT_MIN", "INT_MAX", True),
    ("c_unsigned_int", "unsigned int", "0", "UINT_MAX", False),
    ("c_long", "long", "LONG_MIN", "LONG_MAX", True),
    ("c_unsigned_long", "unsigned long", "0", "ULONG_MAX", False),
    ("c_long_long", "long long", "LLONG_MIN", "LLONG_MAX", True),
    ("c_unsigned_long_long", "unsigned long long", "0", "ULLONG_MAX", False),
    ("c_size_t", "size_t", "0", "SIZE_MAX", False),
    ("c_ptrdiff_t", "ptrdiff_t", "PTRDIFF_MIN", "PTRDIFF_MAX", True),
    ("c_intptr_t", "intptr_t", "INTPTR_MIN", "INTPTR_MAX", True),
    ("c_uintptr_t", "uintptr_t", "0", "UINTPTR_MAX", False),
    ("c_intmax_t", "intmax_t", "INTMAX_MIN", "INTMAX_MAX", True),
    ("c_uintmax_t", "uintmax_t", "0", "UINTMAX_MAX", False),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    flags = []
    if os.name == "nt":
        cc = compiler.parent / "llvm" / "bin" / "clang.exe"
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 f"--sysroot={compiler.parent / 'mingw'}",
                 f"--ld-path={compiler.parent / 'llvm' / 'bin' / 'ld.lld.exe'}",
                 "-rtlib=libgcc", "-static"]

    declarations = "import std.console { print }; " + ("extern \"C\" struct CIntegers {\n" +
                    "".join(f'    {vo} field{vo} as "{vo}_field";\n'
                            for vo, *_ in ALIASES) + "}\n"
                    'extern "C" c_int verify(c_in CIntegers valueData, bool high);\n'
                    'extern "C" void set_high(c_inout CIntegers valueData, c_in CIntegers aliasValue);\n')
    header = ("#include <stdint.h>\n#include <stddef.h>\n"
              "struct CIntegers {\n" +
              "".join(f"    {ctype} {vo}_field;\n" for vo, ctype, *_ in ALIASES) +
              "};\nint verify(const struct CIntegers *, _Bool);\n"
              "void set_high(struct CIntegers *, const struct CIntegers *);\n")
    provider = ('#include "api.h"\n#include <limits.h>\n#include <stdint.h>\n'
                'int verify(const struct CIntegers *p, _Bool high) {\n    return ' +
                " &&\n        ".join(
                    f'p->{vo}_field == ({ctype})(high ? ({hi}) : ({lo}))'
                    for vo, ctype, lo, hi, _ in ALIASES) +
                ';\n}\nvoid set_high(struct CIntegers *p, const struct CIntegers *alias) {\n'
                + "".join(f"    p->{vo}_field = ({ctype})({hi});\n"
                          for vo, ctype, _, hi, _ in ALIASES) +
                "    (void)alias;\n}\n")

    with tempfile.TemporaryDirectory(prefix="meo-native-struct-c-integers-") as directory:
        root = Path(directory)
        source, api, generated = root / "program.meo", root / "api.h", root / "program.c"
        api_source = root / "api.c"
        exe = root / ("program.exe" if os.name == "nt" else "program")
        query_source = root / "limits.c"
        query_exe = root / ("limits.exe" if os.name == "nt" else "limits")
        api.write_text(header, encoding="utf-8")

        query_source.write_text(
            "#include <stdio.h>\n#include <stdint.h>\n#include <stddef.h>\n#include <limits.h>\n"
            "#define P(n,t,l,h) printf(#n \" %zu %d %lld %llu\\n\", sizeof(t), "
            "(int)(sizeof(t) > 8 || ((l) < 0 ? ((t)(h) > INT64_MAX || (t)(l) < INT64_MIN) : "
            "((t)(h) > UINT64_MAX))), (long long)(l), (unsigned long long)(h))\n"
            "int main(void) {\n" +
            "".join(f"    P({vo}, {ctype}, {lo}, {hi});\n"
                    for vo, ctype, lo, hi, _ in ALIASES) +
            "    return 0;\n}\n", encoding="utf-8")
        env = dict(os.environ, TMP=str(root), TEMP=str(root), TMPDIR=str(root))

        def run(*command, success=True, contains=None, status=None):
            result = subprocess.run([str(x) for x in command], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            expected_status = status if status is not None else (0 if success else 1)
            if result.returncode != expected_status or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            return result.stdout

        run(cc, *flags, "-std=c99", "-o", query_exe, query_source)
        limits = {}
        wide_alias = None
        for line in run(query_exe).splitlines():
            name, size, too_wide, minimum, maximum = line.split()
            if int(too_wide):
                wide_alias = name
                break
            limits[name] = (int(minimum), int(maximum))
        if wide_alias:
            # Exotic native widths cannot be represented in Meo storage. The
            # generated read path must fail rather than truncate.
            source.write_text(declarations + "void main() { CIntegers valueData; "
                              f"print(valueData.field{wide_alias}); }}", encoding="utf-8")
            run(compiler, "--emit-c", "--c-header", api, source, generated)
            run(cc, *flags, "-std=c99", "-I", root, "-o", exe, generated,
                *([] if os.name == "nt" else ["-lm"]))
            result = subprocess.run([str(exe)], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != 1 or f"unsupported C integer width for" not in text:
                raise RuntimeError(f"{wide_alias} field read did not reject an exotic width:\n{text}")
            print("PASS exotic native C integer width rejection")
            return
        lows = [str(limits[vo][0]) for vo, *_ in ALIASES]
        highs = [str(limits[vo][1]) for vo, *_ in ALIASES]
        if limits["c_unsigned_long_long"][1] == (1 << 64) - 1:
            assert highs[10] == str((1 << 64) - 1)
        getter_checks = "".join(f"    print(valueData.field{vo} == {value});\n"
                                for (vo, *_), value in zip(ALIASES, lows))
        high_checks = "".join(f"    print(valueData.field{vo} == {value});\n"
                              for (vo, *_), value in zip(ALIASES, highs))
        assignments = "".join(f"    valueData.field{vo} = {value};\n"
                              for (vo, *_), value in zip(ALIASES, highs))
        unsigned_aliases = [vo for vo, *_ , signed in ALIASES if not signed]
        signed_values = ["oneValue" if vo in unsigned_aliases else value
                         for (vo, *_), value in zip(ALIASES, lows)]
        signed_getters = "".join(f"    print(signedValue.field{vo} == 1);\n"
                                 for vo in unsigned_aliases)
        signed_assignments = "".join(f"    signedValue.field{vo} = oneValue;\n"
                                     for vo in unsigned_aliases)
        program = (declarations + "void main() {\n"
                   "    own NativeBuffer before = new NativeBuffer(4);\n"
                   f"    CIntegers valueData = CIntegers({', '.join(lows)});\n"
                   "    unsafe { print(verify(valueData, false)); }\n" + getter_checks +
                   "    int64 oneValue = 1;\n"
                   f"    CIntegers signedValue = CIntegers({', '.join(signed_values)});\n" +
                   signed_getters + signed_assignments + signed_getters +
                   "    unsafe { set_high(valueData, valueData); print(verify(valueData, true)); }\n" +
                   high_checks + assignments +
                   f"    CIntegers constructed = CIntegers({', '.join(highs)});\n"
                   "    unsafe { print(verify(constructed, true)); }\n"
                   "    own NativeBuffer afterOwner = new NativeBuffer(4);\n}\n")
        source.write_text(program, encoding="utf-8")
        api.write_text(header, encoding="utf-8")
        api_source.write_text(provider, encoding="utf-8")
        run(compiler, "--emit-c", "--c-header", api, source, generated)
        run(cc, *flags, "-std=c99", "-I", root, "-o", exe, generated, api_source,
            *([] if os.name == "nt" else ["-lm"]))
        expected = (["1"] + ["true"] * len(ALIASES) +
                    ["true"] * (2 * len(unsigned_aliases)) +
                    ["1"] + ["true"] * len(ALIASES) + ["1"])
        if run(exe).splitlines() != expected:
            raise RuntimeError("native C integer construction, get, set, or inout failed")

        # A same-size signedness mismatch must fail the exact member type check.
        bad_header = header.replace("unsigned int c_unsigned_int_field;",
                                    "int c_unsigned_int_field;")
        api.write_text(bad_header, encoding="utf-8")
        generated.write_text("preserved", encoding="utf-8")
        run(compiler, "--emit-c", "--c-header", api, source, generated, success=False,
            contains="C header signature validation failed")
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("type-mismatched C header modified generated output")
        api.write_text(header, encoding="utf-8")

        for vo, *_ in ALIASES:
            source.write_text(
                f'extern "C" struct Bad {{ {vo}? badValue as "bad"; }} void main() {{}}',
                encoding="utf-8")
            run(compiler, "--emit-c", source, generated, success=False, contains="cannot be nullable")

        # All native limits were constructed and read above. Exercise one
        # overflow on every narrow type, plus negative values for unsigneds.
        base_arguments = list(lows)
        invalid = []
        for index, (vo, _, _, _, signed) in enumerate(ALIASES):
            minimum, maximum = limits[vo]
            if signed and maximum < (1 << 63) - 1:
                invalid.append((index, str(maximum + 1), vo))
            if signed and minimum > -(1 << 63):
                invalid.append((index, str(minimum - 1), vo))
            if not signed:
                invalid.append((index, "-1", vo))
                if maximum < (1 << 64) - 1:
                    invalid.append((index, str(maximum + 1), vo))
        for index, value, vo in invalid:
            # Use a signed expression so the runtime boundary is reached.
            prefix = declarations
            if value == "-1":
                prefix += "int64 negative() { return -1; } "
                value = "negative()"
            arguments = list(base_arguments)
            arguments[index] = value
            source.write_text(prefix + "void main() { "
                              f"CIntegers badValue = CIntegers({', '.join(arguments)}); }}",
                              encoding="utf-8")
            run(compiler, "--emit-c", "--c-header", api, source, generated)
            probe = root / ("probe.exe" if os.name == "nt" else "probe")
            run(cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root,
                "-o", probe, TESTS / "memory/allocations/providers/allocation_probe.c",
                api_source, *([] if os.name == "nt" else ["-lm"]))
            result = subprocess.run([str(probe)], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != 1 or not re.search(r"out of range", text, re.IGNORECASE):
                raise RuntimeError(f"{vo} construction boundary was not rejected:\n{text}")
            assignment = (prefix + "void main() { "
                          f"CIntegers badValue = CIntegers({', '.join(base_arguments)}); "
                          f"badValue.field{vo} = {value}; }}")
            source.write_text(assignment, encoding="utf-8")
            run(compiler, "--emit-c", "--c-header", api, source, generated)
            run(cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root,
                "-o", probe, TESTS / "memory/allocations/providers/allocation_probe.c",
                api_source, *([] if os.name == "nt" else ["-lm"]))
            result = subprocess.run([str(probe)], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != 1 or not re.search(r"out of range", text, re.IGNORECASE):
                raise RuntimeError(f"{vo} assignment boundary was not rejected:\n{text}")

        # The allocation sweep exercises field validation and normal owner
        # cleanup before and after the C struct operations.
        source.write_text(program, encoding="utf-8")
        run(compiler, "--emit-c", "--c-header", api, source, generated)
        probe = root / ("probe.exe" if os.name == "nt" else "probe")
        run(cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root,
            "-o", probe, TESTS / "memory/allocations/providers/allocation_probe.c",
            api_source, *([] if os.name == "nt" else ["-lm"]))
        failed_after_call = False
        baseline = subprocess.run([str(probe), "count"], cwd=root, env=env,
                                  capture_output=True, text=True, timeout=120, check=True)
        count = re.search(r"allocation attempts (\d+)", baseline.stderr)
        if not count or baseline.stdout.splitlines() != expected:
            raise RuntimeError(f"missing native field baseline: {baseline}")
        attempts = int(count[1])
        for failure in range(1, attempts + 2):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode == 0:
                if failure != attempts + 1 or not failed_after_call or result.stdout.splitlines() != expected:
                    raise RuntimeError(f"native integer field allocation sweep missed failures: {text}")
                break
            if result.returncode != 1 or not re.search(r"allocation failed", text, re.IGNORECASE):
                raise RuntimeError(f"native integer field allocation failure leaked: {text}")
            if result.stdout.splitlines() == expected:
                failed_after_call = True
        else:
            raise RuntimeError("native integer field allocation sweep exceeded its limit")
        print("PASS native C integer struct fields")


if __name__ == "__main__":
    main()
