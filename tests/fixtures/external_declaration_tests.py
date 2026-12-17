#!/usr/bin/env python3
"""Exercise external declarations, unsafe calls, and module visibility."""

import argparse
import json
from pathlib import Path
import tempfile

from test_support import run_command


FIXTURES = Path(__file__).resolve().parent
UNAVAILABLE = "external functions require at least one --c-header"
CONFLICT = "conflicting external declarations for 'native'"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    cases = json.loads((FIXTURES / "external_declaration_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="external-tests-") as directory:
        root = Path(directory)
        for case in cases:
            source = root / (case["Name"] + ".vo4")
            output = root / (case["Name"] + ".c")
            source.write_text(case["Source"], encoding="utf-8")
            output.write_text("preserve", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root)
            if status == 0 or case["Error"] not in text:
                raise RuntimeError(f"External test '{case['Name']}' expected '{case['Error']}': {text}")
            if output.read_text(encoding="utf-8") != "preserve":
                raise RuntimeError(f"External test '{case['Name']}' modified the output on failure")

        app, a, b = (root / name / "main.vo4" for name in ("app", "a", "b"))
        for path in (app, a, b):
            path.parent.mkdir()
        output = root / "modules.c"
        app.write_text("module app; import a; import b; void main() {}", encoding="utf-8")
        for first, second, expected, message in (
            ('int64 native(int64 v_x)', 'int64 native(int64 v_y)', UNAVAILABLE,
             "Matching external declarations should reach the validation gate"),
            ('int64 native(int64 v_x)', 'float64 native(int64 v_x)', CONFLICT,
             "Conflicting external declarations were not rejected"),
            ('int64 native(cstring v_text)', 'int64 native(NativePtr v_pointer)', CONFLICT,
             "Conflicting native pointer and C-string declarations were not rejected"),
            ('cstring native()', 'NativePtr native()', CONFLICT,
             "Conflicting borrowed C-string and opaque pointer returns were not rejected"),
            ('cstring native()', 'NativeConstPtr native()', CONFLICT,
             "Conflicting const C-string and opaque pointer returns were not rejected"),
            ('const c_borrow int32 native()', 'const c_borrow int32 native()', UNAVAILABLE,
             "Matching borrowed scalar returns should reach the validation gate"),
            ('const c_borrow int32 native()', 'c_borrow int32 native()', CONFLICT,
             "Conflicting borrowed scalar constness was not rejected"),
            ('const c_borrow int32 native()', 'int32 native()', CONFLICT,
             "Conflicting pointer and value returns were not rejected"),
            ('const c_borrow c_int native()', 'const c_borrow int64 native()', CONFLICT,
             "Conflicting borrowed scalar pointee types were not rejected"),
            ('NativePtr native(NativePtr v_p)', 'NativeConstPtr native(NativeConstPtr v_p)', CONFLICT,
             "Conflicting mutable and const pointer declarations were not rejected"),
            ('int64 native(nativebuffer v_buffer)', 'int64 native(NativePtr v_pointer)', CONFLICT,
             "Conflicting native buffer and pointer declarations were not rejected"),
            ('int64 native(nativebuffer v_buffer)', 'int64 native(const nativebuffer v_buffer)', CONFLICT,
             "Conflicting const and mutable buffer declarations were not rejected"),
            ('c_int native(c_size_t v_value)', 'int64 native(c_size_t v_value)', CONFLICT,
             "Conflicting native integer results were not rejected"),
            ('c_size_t native(c_size_t v_value)', 'uint64 native(c_size_t v_value)', CONFLICT,
             "Size ABI result was confused with its ordinary value type"),
            ('c_int native(c_size_t v_value)', 'c_int native(int64 v_value)', CONFLICT,
             "Conflicting native integer parameters were not rejected"),
            ('c_size_t native(c_size_t v_value)', 'c_size_t native(uint64 v_value)', CONFLICT,
             "Size ABI parameter was confused with its ordinary value type"),
            ('int64 native(nativeresource v_value)', 'int64 native(NativePtr v_value)', CONFLICT,
             "Conflicting native resource and pointer parameters were not rejected"),
        ):
            a.write_text(f'module a; extern "C" {first};', encoding="utf-8")
            b.write_text(f'module b; extern "C" {second};', encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", app, output], root)
            if status == 0 or expected not in text:
                raise RuntimeError(f"{message}: {text}")
        a.write_text('module a; extern "C" int64 native(int64 v_x);', encoding="utf-8")
        for program, message in (
            ('module app; import a; void main() { unsafe { print(a.native(1)); } }',
             "Cross-module external call was not rejected"),
            ('module app; import a { native }; void main() {}', "External function import was not rejected"),
        ):
            app.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", app, output], root)
            if status == 0 or "'a.native' is private" not in text:
                raise RuntimeError(f"{message}: {text}")
        print(f"PASS external declarations and unsafe calls ({len(cases)} cases and module checks)")


if __name__ == "__main__":
    main()
