"""Focused V1 checks. Run against the retained 11.1 tree, one host at a time."""
import sys
from pathlib import Path
if not __package__:
    sys.path.append(str(Path(__file__).resolve().parents[3]))
import argparse
from tests.compiler.analysis.frontend_capabilities import library_trace
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys

from tests.compiler.analysis.frontend_baseline import check, identity, run

# One execution per case, including the expected active-iterator rejection.
# Never enter the runtime harness's optional fault or stress modes here.
OWNERSHIP = """
cleanup_nested_routes construction_partial strong_scope_cleanup embedded_lifetime
nullable_revalidate suspension_weak channel_isolates indexed_weak iterator_mutate_weak
cursor_pair_weak iterator_generic_weak iterator_weak struct_collection_weak_expiry
nested_weak_lists transfer
""".split()

PROGRAMS = """
enums_basic flags_basic switch_basic flow_consolidation generic_ownership_effects
integer_widths numeric_conversions nullable_promotion constructors
abstract_interfaces static_initializer_failure generic_inference_pairs generic_callable_aliases
generic_consolidation strong_scope_cleanup embedded_lifetime nullable_revalidate
closure_owner_scope construction_partial finally_jumps exception_rethrow
evaluation_order atomic_blocks suspension_weak channel_generic_collections
native_conversion_policy generic_structs static_owner_write iterator_lifetime
phase96_templates integer_widths_overflow integer_widths_div_overflow
""".split()
REJECTIONS = """
integer_width_mismatch flags_precedence enum_implicit_conversion switch_duplicate
promote_branch static_private_write iterator_resource generic_struct_mismatch
runtime_value suspend_flow_cleanup generic_resource_alias strong_parameter
char4_escape char4_multiple numeric_conversion_argument numeric_conversion_nullable_receiver
nonvirtual_override override_visibility inherited_private static_cycle_self
static_strong_reassignment generic_callable_constraint generic_interface_constraint owner_reassignment
strong_field embedded_transfer cast_owner_escape closure_rebind_inner
finally_return finally_break finally_continue atomic_yield
suspend_constructor_yield message_weak generic_resource_const int8_literal_overflow
generic_inference_conflict generic_collection_null_inference exception_rethrow generic_resource_invalid_release
""".split()
LEXICAL = {
    "path": ("void main() {}", True),
    "letter": ("void đôi2() {} void main() { đôi2(); }", True),
    "ascii_digit": ("void 2a() {} void main() {}", False),
    # Historical 11.1 observations. Only the approved 11.7 digit case changes.
    "unicode_digit": ("void ٢a() {} void main() {}", True),
    "symbol": ("void ☃() {} void main() {}", True),
    "combining": ("void a\u0301() {} void main() {}", True),
    "reserved": ("void atomic() {} void main() {}", False),
    "context": ("void readiness() {} void main() { readiness(); }", True),
    "operators": (r"/* hi */ void main() { char4 cValue = '\n'; int64 iValue = 6 * 2 / 3; } // end", True),
    "comment": ("void main() {} /*", False),
    "narrow": ("void main() { int64 aValue = 300; int8 bValue = aValue; }", False),
    "mixed": ("void main() { int8 aValue = 1; int16 bValue = 2; int16 cValue = aValue + bValue; }", False),
}


EXTRA = ["retained_callback", "transfer", "reject_atomic_transfer", "zero_divisor"]
TRANSFER = """import std.console { print };
extern "C" struct Item;
extern "C" c_owned Item acquire(c_int modeValue);
extern "C" void release(c_inout Item p);
extern "C" bool queue_take(c_take_if_true Item p);
extern "C" c_int releases();
void test(int64 modeValue) { unsafe {
    own NativeResource itemOwner = new NativeResource(acquire(modeValue), release);
    print(queue_take(transfer itemOwner));
    print(itemOwner.isOpen());
} }
void main() { test(0); test(1); unsafe { print(releases()); } }
"""
HEADER = """struct Item;
struct Item *acquire(int);
void release(struct Item *);
_Bool queue_take(struct Item *);
int releases(void);
"""
PROVIDER = """#include <stdlib.h>
struct Item { int mode; };
static int count;
static struct Item item;
struct Item *acquire(int mode) {
    if (count != mode) abort();
    item.mode = mode;
    return &item;
}
void release(struct Item *p) {
    if (p != &item || count != p->mode) abort();
    ++count;
}
_Bool queue_take(struct Item *p) {
    if (!p->mode) return 0;
    release(p);
    return 1;
}
int releases(void) { return count; }
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("base", "record", "save"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--legacy-identifiers", action="store_true",
                        help="reproduce pre-11.7 candidates with the leading Unicode digit defect")
    subset = parser.add_mutually_exclusive_group()
    subset.add_argument("--extra-only", action="store_true")
    subset.add_argument("--ownership-reference", type=Path,
                        help="compare ownership C against this matched compiler and run counted cases")
    parser.add_argument("--candidate", type=Path,
                        help="test a new compiler with the pinned library and fixtures")
    args = parser.parse_args()
    base, out = args.base.resolve(), args.save.resolve()
    out.mkdir(parents=True)
    host, directory, name = {
        "win32": ("windows", "windows", "meo.exe"),
        "linux": ("linux", "linux", "meo"),
        "darwin": ("mac", "install", "meo"),
    }[sys.platform]
    tool = args.candidate.resolve() if args.candidate else base / directory / name
    expected = json.loads(args.record.read_text(encoding="utf8"))[host]["candidate"]
    pinned_tool = base / directory / name
    for key, value in identity(pinned_tool, out).items():
        check(expected[key] == value, key)
    if args.candidate:
        folder = out / "candidate"
        folder.mkdir()
        candidate = identity(tool, folder)
        print("candidate", candidate, flush=True)
        check(candidate["files"] == expected["files"], "candidate file count")
        library = pinned_tool.parent / "stdlib"
        for source in library.rglob("*"):
            if source.is_file():
                installed = tool.parent / "stdlib" / source.relative_to(library)
                check(source.read_bytes().replace(b"\r\n", b"\n") ==
                      installed.read_bytes().replace(b"\r\n", b"\n"), installed)
    fixtures = base / "src/tests/fixtures"
    harness = fixtures.parent / "harness"
    cases = {c["Name"]: c for c in json.loads((harness / "runtime_cases.json").read_bytes())}
    errors = json.loads((harness / "rejection_cases.json").read_bytes())["rejections"]
    errors.update(ascii_digit="expected an identifier", reserved="expected an identifier",
                  comment="unterminated block comment", narrow="expected int8, got int64",
                  mixed="int8")
    digit_fix = args.candidate and not args.legacy_identifiers
    errors["unicode_digit"] = "identifier cannot begin with a decimal digit"
    cc = ["/usr/bin/clang", "-pthread"]
    if host == "windows":
        bin_dir = tool.parent / "llvm/bin"
        cc = [bin_dir / "clang.exe", "--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(tool.parent / "mingw"), "--ld-path=" + str(bin_dir / "ld.lld.exe"),
              "-rtlib=libgcc", "-static"]
    results = {}
    cases["transfer"] = dict(Output="false\ntrue\ntrue\nfalse\n2", Status=0)
    cases["zero_divisor"] = cases["integer_widths_div_overflow"]
    core = [*LEXICAL, *("reject_" + n for n in REJECTIONS), *PROGRAMS]
    selected = EXTRA if args.extra_only else core + EXTRA
    if args.ownership_reference:
        selected = OWNERSHIP
    for key in selected:
        folder = out / key
        folder.mkdir()
        source = fixtures / (key + ".meo")
        ok = key in cases
        options, native = [], []
        if key == "retained_callback":
            options = ["--c-header", source.with_suffix(".h")]
            shutil.copyfile(fixtures / "retained_callback_probe.h", folder / "retained_callback_probe.h")
        if key == "transfer":
            source = folder / "main.meo"
            source.write_text(TRANSFER)
            (folder / "item.h").write_text(HEADER)
            (folder / "item.c").write_text(PROVIDER)
            options = ["--c-header", folder / "item.h"]
            native = [folder / "item.c"]
        if key == "zero_divisor":
            source = folder / "main.meo"
            source.write_text('import std.console { print }; void main() { int64 dValue = 0; print(1 / dValue); }')
        if key in LEXICAL:
            body, ok = LEXICAL[key]
            if digit_fix and key == "unicode_digit":
                ok = False
            source = folder / ("đường.meo" if key == "path" else "main.meo")
            source.write_bytes(body.encode())
        generated = folder / "program.c"
        if args.ownership_reference:
            check(ok and source.is_file(), key)
            old = args.ownership_reference.resolve()
            run([old, "--emit-c", *options, source, generated], folder)
            original = generated.read_bytes().replace(library_trace(old), library_trace(tool))
        generated.write_bytes(b"preserve")
        p, _ = run([tool, "--emit-c", *options, source, generated], folder, 0 if ok else 1)
        if args.ownership_reference:
            check(generated.read_bytes() == original, (key, "ownership C changed"))
        result = results[key] = dict(accepted=ok)
        if not ok:
            check(generated.read_bytes() == b"preserve" and source.name in p.stderr and
                  errors[key] in p.stderr, (key, p.stderr))
            result["error"] = p.stderr.split(source.name, 1)[1].strip()
        else:
            check(generated.stat().st_size > 8, key)
        if key in cases:
            case = cases[key]
            flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-DMEO_REPORT_LIVE_BYTES"]
            if "Workers" in case:
                flags += ["-DISOLATE_PROBE", "-DMEO_WORKERS=1"]
            if key == "retained_callback":
                flags.append("-DMEO_CALLBACK_PROBE")
            exe = folder / "check.exe"
            run([*cc, "-std=c99", *flags, "-I", folder, fixtures / "allocation_probe.c",
                 *native, "-lm", "-o", exe], folder)
            p, _ = run([exe, "count"], folder, case["Status"])
            match = re.search(r"peak (\d+) final 0\s+allocation attempts (\d+)\s*$", p.stderr)
            check(match and (p.stdout + p.stderr[:match.start()]).strip() == case["Output"].strip(),
                  (key, p.stdout, p.stderr))
            result.update(peak=int(match[1]), attempts=int(match[2]), final=0,
                          status=p.returncode, output_hash=hashlib.sha256(
                              (p.stdout + p.stderr[:match.start()]).strip().encode()).hexdigest())
        print(key, result, flush=True)
        (out / "results.json").write_text(json.dumps(results, indent=2), encoding="utf8")
    if args.ownership_reference:
        print("PASS", len(results), "ownership programs, C parity and zero final bytes")
    elif args.candidate:
        reference = json.loads(args.record.with_name("phase-11-rules.json").read_bytes())["results"]
        for key, result in results.items():
            observed = {k: v for k, v in result.items() if k != "peak"}
            pinned = {k: v for k, v in reference[key].items() if k != "peak_bytes"}
            if digit_fix and key == "unicode_digit":
                check(pinned == {"accepted": True}, pinned)
                pinned = dict(accepted=False, error=":1: " + errors[key])
            check(observed == pinned, (key, observed, pinned))
        check(args.extra_only or results.keys() == reference.keys(), "case set changed")
        print("PASS", len(results), "candidate cases")


if __name__ == "__main__":
    main()
