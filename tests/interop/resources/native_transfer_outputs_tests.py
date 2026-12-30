#!/usr/bin/env python3
"""Transfer + owned outputs/results: immediate reuse, alias and failure ledger."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import sys
import tempfile

from tests.support.test_support import build_windows_executable, run_command

ROOT = TESTS.parent
FIXTURES = TESTS
DECL = "import std.console { print }; " + '''
extern "C" struct Combo { char4 v_ch as "ch"; c_int v_mode as "mode"; }
extern "C" c_owned Combo combo_open(c_int v_mode);
extern "C" void combo_close(c_inout Combo v_p);
extern "C" c_owned Combo combo_direct(c_take_if_nonnull Combo v_p, c_int v_mode);
extern "C" c_owned Combo combo_direct_null(c_take_if_null Combo v_p, c_int v_mode);
extern "C" c_int combo_literal_eq(c_take_if_eq(-7) Combo v_p, c_owned_out Combo v_a, c_owned_out Combo v_b, c_owned_out Combo v_c, c_inout char4 v_ch, c_inout c_uintmax_t[] v_values, c_int v_mode);
extern "C" c_int combo_literal_ne(c_take_if_ne(-7) Combo v_p, c_owned_out Combo v_a, c_owned_out Combo v_b, c_owned_out Combo v_c, c_inout char4 v_ch, c_inout c_uintmax_t[] v_values, c_int v_mode);
extern "C" c_owned Combo combo_pair(c_take_if_null Combo v_a, c_take_if_nonnull Combo v_b, c_owned_out Combo v_out, c_int v_mode);
extern "C" c_owned Combo combo_pair_always(c_take_always Combo v_a, c_take_if_nonnull Combo v_b, c_owned_out Combo v_out, c_int v_mode);
extern "C" c_int combo_partial(c_owned_out Combo v_a, c_owned_out Combo v_b);
extern "C" c_int combo_mixed(c_take_if_nonzero Combo v_input, c_owned_out_if_zero Combo v_out, c_int v_result);
'''
PARAMS = ('Combo v_p, c_owned_out Combo v_a, c_owned_out Combo v_b, '
          'c_owned_out Combo v_c, c_inout char4 v_ch, '
          'c_inout c_uintmax_t[] v_values, c_int v_mode')
for result, name, policy in (
    ("bool", "combo_call", "true"), ("c_int", "combo_status", "nonzero"),
    ("void", "combo_always", "always"),
    ("c_owned Combo", "combo_factory", "nonnull"),
    ("c_owned Combo", "combo_factory_null", "null"),
):
    DECL += f'extern "C" {result} {name}(c_take_if_{policy} {PARAMS});\n'.replace(
        "c_take_if_always", "c_take_always")
HEADER = '''
#include <stdint.h>
struct Combo { uint32_t ch; int mode; };
struct Combo *combo_open(int); void combo_close(struct Combo *);
struct Combo *combo_direct(struct Combo *, int);
struct Combo *combo_direct_null(struct Combo *, int);
struct Combo *combo_pair(struct Combo *, struct Combo *, struct Combo **, int);
struct Combo *combo_pair_always(struct Combo *, struct Combo *, struct Combo **, int);
int combo_partial(struct Combo **, struct Combo **);
int combo_mixed(struct Combo *, struct Combo **, int);
'''
CPARAMS = 'struct Combo *, struct Combo **, struct Combo **, struct Combo **, uint32_t *, uintmax_t *, int'
for result, name in (("_Bool", "combo_call"), ("int", "combo_status"),
                     ("void", "combo_always"), ("struct Combo *", "combo_factory"),
                     ("struct Combo *", "combo_factory_null"),
                     ("int", "combo_literal_eq"), ("int", "combo_literal_ne")):
    HEADER += f"{result} {name}({CPARAMS});\n"
ARGS = "transfer s_input, s_a, s_b, s_c, v_ch, s_values, v_mode"
BODY = '''
    NativeResource s_input = new NativeResource(combo_open(v_mode), combo_close);
    NativeResource s_a = new NativeResource(null, combo_close);
    NativeResource s_b = new NativeResource(null, combo_close);
    NativeResource s_c = new NativeResource(null, combo_close);
    char4 v_ch = 'A';
    List<uint64> s_values = new List<uint64>(); s_values.add(4);
    if (v_factory) {
        if (v_mode == 0 || v_mode == 6 || v_mode == 12 || v_mode == 16 || v_mode == 20) {
            NativeResource s_f_null = new NativeResource(combo_factory_null(ARGS), combo_close);
            NativeBuffer s_post_null = new NativeBuffer(1);
        } else {
            NativeResource s_f = new NativeResource(combo_factory(ARGS), combo_close);
            NativeBuffer s_post_factory = new NativeBuffer(1);
        }
    } else {
        combo_call(ARGS);
        NativeBuffer s_post_call = new NativeBuffer(1);
    }
'''.replace("ARGS", ARGS)


def simulate_wide_copyback(path):
    """Trigger the genuine unsupported-width fatal branch on ordinary hosts."""
    code = path.read_text(encoding="utf-8")
    signature = ("static uint64_t meo_native_uintmax_result(uintmax_t value) {\n"
                 "    if (UINTMAX_MAX > UINT64_MAX)")
    if code.count(signature) != 1:
        raise RuntimeError("could not locate staged uintmax_t result guard")
    path.write_text(code.replace(signature, signature.replace(
        "UINTMAX_MAX > UINT64_MAX", "value == 1234567")), encoding="utf-8")


def check(compiler, cc, asan=False):
    from compiler_sources import sources
    with tempfile.TemporaryDirectory(prefix="native-transfer-outputs-") as directory:
        root = Path(directory)

        def checked(command):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{command}: {status}\n{text}")
            return text

        def cbuild(exe, inputs, includes=(), flags=()):
            if os.name == "nt":
                build_windows_executable(compiler, exe, inputs, root,
                                         include_dirs=includes, extra_flags=flags)
            else:
                checked([cc, "-std=c99", *flags,
                         *(x for p in includes for x in ("-I", p)),
                         "-o", exe, *inputs, "-lm", "-pthread"])

        source, output, header = root / "combo.meo", root / "program.c", root / "api.h"
        header.write_text(HEADER, encoding="utf-8")

        def emit(program, error=None):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if error:
                if status == 0 or error not in text:
                    raise RuntimeError(f"expected {error}, got {status}\n{text}")
            elif status:
                raise RuntimeError(f"emit failed: {status}\n{text}")

        # Both source argument orders must reject a single owner used twice.
        for call in (ARGS.replace("s_a", "s_input"),
                     ARGS.replace("transfer s_input, s_a", "s_a, transfer s_input")):
            declaration = DECL
            if call.startswith("s_a"):
                declaration = declaration.replace(
                    "c_take_if_true Combo v_p, c_owned_out Combo v_a",
                    "c_owned_out Combo v_a, c_take_if_true Combo v_p")
                call = call.replace("s_a, transfer s_input", "s_input, transfer s_input")
            emit(declaration + "void main() { unsafe { int64 v_mode = 1; bool v_factory = false;" +
                 BODY[:BODY.index("    if (v_factory)")] + f"combo_call({call}); }} }}",
                 "transfer owner cannot also be passed")

        # Failed acquisition, partial publication and replacement of a live owner.
        emit(DECL + """void main() { unsafe {
            NativeResource s_old = new NativeResource(combo_open(1), combo_close);
            NativeResource s_first = new NativeResource(null, combo_close);
            NativeResource s_second = new NativeResource(null, combo_close);
            print(combo_partial(s_first, s_second));
            print(s_first.isOpen()); print(s_second.isOpen());
            s_old = transfer s_first;
            print(s_old.isOpen());
        } }""")
        exe = root / "partial.exe"
        cbuild(exe, [FIXTURES / "memory/allocations/providers/allocation_probe.c",
                     FIXTURES / "interop/resources/providers/native_transfer_outputs_provider.c"], [root])
        status, text = run_command([exe], root)
        events = (root / "combo-calls").read_text()
        (root / "combo-calls").unlink()
        if status or text != "-7\ntrue\nfalse\ntrue" or events != "OOVV":
            raise RuntimeError((status, text, events))

        # Complete application status/policy ABI checks and retained-state checks.
        for name, mode, factory, expected in (
            ("combo_call", 0, False, "true"), ("combo_call", 1, False, "false"),
            ("combo_status", 0, False, "true"), ("combo_status", 1, False, "false"),
            ("combo_always", 1, False, "false"),
            ("combo_call", 0, True, "true"), ("combo_call", 1, True, "false"),
            ("combo_call", 11, True, "true"), ("combo_call", 12, True, "false"),
        ):
            emit(DECL + f"void main() {{ unsafe {{ int64 v_mode = {mode}; "
                 f"bool v_factory = {str(factory).lower()};" +
                 BODY.replace("combo_call(", name + "(") +
                 "print(s_input.isOpen()); print(v_ch); print(s_values[0]); } }")
            simulate_wide_copyback(output)
            exe = root / "application.exe"
            cbuild(exe, [FIXTURES / "memory/allocations/providers/allocation_probe.c",
                         FIXTURES / "interop/resources/providers/native_transfer_outputs_provider.c"], [root])
            status, text = run_command([exe], root)
            events = (root / "combo-calls").read_text()
            (root / "combo-calls").unlink()
            if status or text != expected + "\nB\n9" or events.count("O") != events.count("C") + events.count("V"):
                raise RuntimeError(f"combined application {name}/{mode}: {status} {events}\n{text}")

        for mode, expected in ((0, "0\ntrue\ntrue"), (1, "1\nfalse\nfalse")):
            emit(DECL + f'''void main() {{ unsafe {{
                NativeResource s_input = new NativeResource(combo_open({mode}), combo_close);
                NativeResource s_out = new NativeResource(null, combo_close);
                print(combo_mixed(transfer s_input, s_out, {mode}));
                print(s_input.isOpen()); print(s_out.isOpen());
            }} }}''')
            exe = root / "mixed.exe"
            cbuild(exe, [FIXTURES / "memory/allocations/providers/allocation_probe.c",
                         FIXTURES / "interop/resources/providers/native_transfer_outputs_provider.c"], [root])
            status, text = run_command([exe], root)
            events = (root / "combo-calls").read_text()
            (root / "combo-calls").unlink()
            if status or text != expected or events.count("T") != 1 or \
                    events.count("O") != events.count("C") + events.count("V"):
                raise RuntimeError(f"mixed conditional output/transfer mode {mode}: {status} {events}\n{text}")

        # Generate the same calls through the embeddable library API.
        program = ("module pilot; " + DECL.removeprefix("import std.console { print }; ") +
                   'export "C" int64 exercise(int64 v_mode, bool v_factory) { unsafe {' +
                   BODY + '''return 42; } }
export "C" int64 direct(int64 v_mode) { unsafe {
    NativeResource s_direct_input = new NativeResource(combo_open(v_mode), combo_close);
    if (v_mode == 0 || v_mode == 2 || v_mode == 3) {
        NativeResource s_direct_null = new NativeResource(
            combo_direct_null(transfer s_direct_input, v_mode), combo_close);
        NativeBuffer s_post_direct_null = new NativeBuffer(1);
    } else {
        NativeResource s_direct_result = new NativeResource(
            combo_direct(transfer s_direct_input, v_mode), combo_close);
        NativeBuffer s_post_direct = new NativeBuffer(1);
    }
    return 42;
} }
export "C" int64 pair(int64 v_mode) { unsafe {
    NativeResource s_a = new NativeResource(combo_open(v_mode), combo_close);
    NativeResource s_b = new NativeResource(combo_open(v_mode), combo_close);
    NativeResource s_out = new NativeResource(null, combo_close);
    NativeResource s_result = new NativeResource(
        combo_pair(transfer s_a, transfer s_b, s_out, v_mode), combo_close);
    NativeBuffer s_post_pair = new NativeBuffer(1);
    return 42;
} }
export "C" int64 pair_always(int64 v_mode) { unsafe {
    NativeResource s_a = new NativeResource(combo_open(v_mode), combo_close);
    NativeResource s_b = new NativeResource(combo_open(v_mode), combo_close);
    NativeResource s_out = new NativeResource(null, combo_close);
    NativeResource s_result = new NativeResource(
        combo_pair_always(transfer s_a, transfer s_b, s_out, v_mode), combo_close);
    NativeBuffer s_post_pair = new NativeBuffer(1);
    return 42;
} }
export "C" int64 mixed(int64 v_mode) { unsafe {
    NativeResource s_input = new NativeResource(combo_open(v_mode), combo_close);
    NativeResource s_out = new NativeResource(null, combo_close);
    combo_mixed(transfer s_input, s_out, v_mode);
    NativeBuffer s_post_mixed = new NativeBuffer(1);
    return 42;
} }
export "C" int64 literal(int64 v_mode, bool v_neq) { unsafe {
    NativeResource s_input = new NativeResource(combo_open(v_mode), combo_close);
    NativeResource s_a = new NativeResource(null, combo_close);
    NativeResource s_b = new NativeResource(null, combo_close);
    NativeResource s_c = new NativeResource(null, combo_close);
    char4 v_ch = 'A';
    List<uint64> s_values = new List<uint64>(); s_values.add(4);
    if (v_neq) {
        combo_literal_ne(transfer s_input, s_a, s_b, s_c, v_ch, s_values, v_mode);
    } else {
        combo_literal_eq(transfer s_input, s_a, s_b, s_c, v_ch, s_values, v_mode);
    }
    NativeBuffer s_post = new NativeBuffer(1);
    return 42;
} }
export "C" int64 value() { return 7; }''')
        generator = root / "generate.c"
        generator.write_text('''
#include "compiler.h"
#include <string.h>
static int package;
static const MeoSource source = {"pilot/main.meo", PROGRAM};
static const void *resolve(void *c, const void *r, const char *n) {
    (void)c; (void)r; (void)n; return NULL;
}
static int load(void *c, const void *o, const char *n, const MeoSource **s, size_t *count) {
    (void)c; if (o != &package || strcmp(n, "pilot")) return 0;
    *s = &source; *count = 1; return 1;
}
static int validate(void *c, FILE *g, FILE *d, FILE *s) {
    (void)c; (void)g; (void)d; (void)s; return 1;
}
int main(void) {
    FILE *g = fopen("combo.c", "wb"), *h = fopen("combo.h", "wb");
    FILE *d = tmpfile(), *s = tmpfile();
    if (!g || !h || !d || !s) return 2;
    int ok = meo_generate_scoped_native_library_with_options(&source, 1, g,
        &package, resolve, load, NULL, d, s, h, validate, NULL, 0);
    if (fclose(g) || fclose(h)) return 2;
    fclose(d); fclose(s); return !ok;
}
'''.replace("PROGRAM", json.dumps(program)), encoding="utf-8")
        units = [ROOT / "compiler" / "src" / "core" / "compiler.c"]
        units += [p for group in ("core", "sema", "frontend", "codegen") for p in sources(group)]
        gen_exe = root / "generate.exe"
        cbuild(gen_exe, [generator, *units],
               [ROOT / "compiler" / "include", ROOT / "compiler" / "src", ROOT / "compiler" / "src" / "core", ROOT / "driver", ROOT / "runtime"])
        checked([gen_exe])
        simulate_wide_copyback(root / "combo.c")
        # Run every case with deterministic immediate reuse AND real malloc.
        # Every allocation failure is checked for balanced provider/runtime
        # ledgers, untouched output sentinels, and persistent context poisoning.
        for real in (False, True):
            probe = root / "library.exe"
            flags = ["-DCOMBO_REAL_ALLOC"] if real else []
            cbuild(probe, [FIXTURES / "interop/resources/providers/native_transfer_outputs_probe.c"],
                   [root, FIXTURES], flags)
            checked([probe])
        if asan:
            probe = root / "asan-library"
            cbuild(probe, [FIXTURES / "interop/resources/providers/native_transfer_outputs_probe.c"],
                   [root, FIXTURES], ["-DCOMBO_REAL_ALLOC", "-fsanitize=address",
                                      "-fno-omit-frame-pointer", "-g", "-O0"])
            checked([probe])
        invalid = ('module pilot; extern "C" int8 invalid(c_owned_out_if_eq(128) int8 v_p); '
                   'export "C" int64 value() { return 7; }')
        generator.write_text(generator.read_text(encoding="utf-8").replace(
            json.dumps(program), json.dumps(invalid)), encoding="utf-8")
        cbuild(gen_exe, [generator, *units],
               [ROOT / "compiler" / "include", ROOT / "compiler" / "src", ROOT / "compiler" / "src" / "core", ROOT / "driver", ROOT / "runtime"])
        checked([gen_exe])
        consumer = root / "consumer.c"
        consumer.write_text("int main(void) { return 0; }\n", encoding="utf-8")
        try:
            cbuild(root / "invalid.exe", [root / "combo.c", consumer],
                   flags=["-DMEO_LIBRARY_RUNTIME", "-DMEO_NATIVE_TRANSFER_LITERAL_CHECKS=1"])
        except RuntimeError as error:
            if "meo_native_transfer_literal_out_of_range" not in str(error):
                raise
        else:
            raise RuntimeError("generated C accepted an out-of-range owned-output predicate")
        print("PASS transfer + owned outputs/factory: multi-policy reuse, retained aliases, p/p/q, direct aliases, "
              "char4/staged-array fatals, library poison/sentinels, allocation sweeps (pool + malloc)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    args = parser.parse_args()
    if args.asan and not sys.platform.startswith("linux"):
        parser.error("--asan requires Linux AddressSanitizer")
    check(args.compiler.resolve(), args.cc.resolve(), args.asan)
