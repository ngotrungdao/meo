#!/usr/bin/env python3
"""Exercise external declarations, unsafe calls, and module visibility."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import tempfile

from tests.support.test_support import run_command


FIXTURES = TESTS
UNAVAILABLE = "external functions require at least one --c-header"
CONFLICT = "conflicting external declarations for 'native'"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    cases = json.loads((FIXTURES / "interop/providers/external_declaration_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="external-tests-") as directory:
        root = Path(directory)
        for case in cases:
            source = root / (case["Name"] + ".meo")
            output = root / (case["Name"] + ".c")
            source.write_text(case["Source"], encoding="utf-8")
            output.write_text("preserve", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root)
            if status == 0 or case["Error"] not in text:
                raise RuntimeError(f"External test '{case['Name']}' expected '{case['Error']}': {text}")
            if output.read_text(encoding="utf-8") != "preserve":
                raise RuntimeError(f"External test '{case['Name']}' modified the output on failure")

        app, a, b = (root / name / "main.meo" for name in ("app", "a", "b"))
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
            ('c_owned c_char native()', 'c_owned c_char native()', UNAVAILABLE,
             "Matching owned pointer returns should reach the validation gate"),
            ('c_owned c_char native()', 'c_borrow c_char native()', CONFLICT,
             "Owned and borrowed pointer contracts were not distinguished"),
            ('c_owned c_char native()', 'const c_owned c_char native()', CONFLICT,
             "Owned pointer constness was not distinguished"),
            ('c_ptr c_int native()', 'c_ptr c_int native()', UNAVAILABLE,
             "Matching erased pointer declarations should reach validation"),
            ('c_ptr c_int native()', 'const c_ptr c_int native()', CONFLICT,
             "Erased pointer constness was not distinguished"),
            ('c_ptr c_int native()', 'c_owned c_int native()', CONFLICT,
             "Erased and owned pointer results were not distinguished"),
            ('void native(c_ptr c_int v_p)', 'void native(c_inout c_int v_p)', CONFLICT,
             "Erased and scoped pointer parameters were not distinguished"),
            ('void native(c_ptr c_int v_p)', 'void native(const c_ptr c_int v_p)', CONFLICT,
             "Erased parameter constness was not distinguished"),
            ('void native(c_in const c_ptr c_int? v_p)', 'void native(c_in const c_ptr c_int? v_q)', UNAVAILABLE,
             "Matching pointer-to-pointer declarations should reach validation"),
            ('void native(c_in const c_ptr c_int v_p)', 'void native(c_inout const c_ptr c_int v_p)', CONFLICT,
             "Pointer-slot constness was not distinguished"),
            ('void native(c_in const c_ptr c_int v_p)', 'void native(c_in c_ptr c_int v_p)', CONFLICT,
             "Pointer pointee constness was not distinguished"),
            ('void native(c_inout c_ptr c_int? v_p)', 'void native(c_inout c_ptr c_int v_p)', CONFLICT,
             "Pointer-to-pointer nullability was not distinguished"),
            ('void native(c_inout c_ptr c_int v_p)', 'void native(c_inout c_ptr c_long v_p)', CONFLICT,
             "Pointer-to-pointer pointee type was not distinguished"),
            ('void native(c_in int32? v_x)', 'void native(c_in int32? v_x)', UNAVAILABLE,
             "Matching nullable borrows should reach the validation gate"),
            ('void native(c_in int32? v_x)', 'void native(c_in int32 v_x)', CONFLICT,
             "Conflicting scalar pointer nullability was not rejected"),
            ('void native(c_in int32? v_x)', 'void native(c_inout int32? v_x)', CONFLICT,
             "Conflicting nullable pointer constness was not rejected"),
            ('void native(c_in c_int[]? v_x)', 'void native(c_in c_int[]? v_y)', UNAVAILABLE,
             "Matching nullable array borrows should reach validation"),
            ('void native(c_in c_int[]? v_x)', 'void native(c_in c_int[] v_x)', CONFLICT,
             "Array nullability was not distinguished"),
            ('void native(c_in c_int[]? v_x)', 'void native(c_inout c_int[]? v_x)', CONFLICT,
             "Array constness was not distinguished"),
            ('void native(c_in c_int[]? v_x)', 'void native(c_in int64[]? v_x)', CONFLICT,
             "Array native pointee was not distinguished"),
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
            ('c_int native(c_owned_out_if_zero c_int v_out)',
             'c_int native(c_owned_out_if_zero c_int v_value)', UNAVAILABLE,
             "Matching conditional owned-output declarations should reach validation"),
            ('c_int native(c_owned_out_if_zero c_int v_out)',
             'c_int native(c_owned_out_if_nonzero c_int v_out)', CONFLICT,
             "Conditional owned-output predicates were not compared across modules"),
            ('c_int native(c_owned_out_if_eq(7) c_int v_out)',
             'c_int native(c_owned_out_if_eq(8) c_int v_out)', CONFLICT,
             "Conditional owned-output literals were not compared across modules"),
            ('c_int native(c_owned_out_if_ne(7) c_int v_out)',
             'c_int native(c_owned_out_if_ne(7) c_int v_out)', UNAVAILABLE,
             "Matching conditional owned-output literals should reach validation"),
            ('c_int native(c_owned_out_if_zero c_int v_out)',
             'c_int native(const c_owned_out_if_zero c_int v_out)', CONFLICT,
             "Conditional owned-output pointee constness was not distinguished"),
            ('c_int native(c_release_if_nonzero NativePtr v_p)',
             'c_int native(c_release_if_nonzero NativePtr v_q)', UNAVAILABLE,
             "Matching status-release contracts should reach validation"),
            ('c_int native(c_release_if_nonzero NativePtr v_p)',
             'c_int native(NativePtr v_p)', CONFLICT,
             "Status-release consumption contract was not distinguished"),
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
            ('module app; import std.console { print }; import a; void main() { unsafe { print(a.native(1)); } }',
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
