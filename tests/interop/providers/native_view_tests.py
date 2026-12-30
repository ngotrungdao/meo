#!/usr/bin/env python3
"""Bounded byte views: end-to-end access, invalidation, rejection and cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import ctypes
import os
import re
import shutil
import sys
import tempfile

from tests.support.test_support import (build_windows_coff_archive, build_windows_executable,
                          find_archiver, run_command as support_run_command)

FIXTURES = TESTS
DECL = "import std.console { print }; " + '''
extern "C" c_owned uint8 acquire();
extern "C" const c_owned uint8 acquire_const();
extern "C" void release(c_inout uint8 v_p);
extern "C" void release_const(c_in uint8 v_p);
extern "C" bool consume(c_take_if_true uint8 v_p, bool v_yes);
extern "C" void reacquire(c_owned_out uint8 v_p);
extern "C" int64 release_count();
'''
HEADER = '''
#include <stdint.h>
uint8_t *acquire(void); const uint8_t *acquire_const(void);
void release(uint8_t *); void release_const(const uint8_t *);
_Bool consume(uint8_t *, _Bool); void reacquire(uint8_t **);
int64_t release_count(void);
'''
PROVIDER = '''
#include "api.h"
#include <stdlib.h>
uint8_t *acquire(void) { return calloc(64, 1); }
const uint8_t *acquire_const(void) { return acquire(); }
static int64_t released;
int64_t release_count(void) { return released; }
void release(uint8_t *p) { ++released; free(p); }
void release_const(const uint8_t *p) { release((void *)p); }
_Bool consume(uint8_t *p, _Bool yes) { if (yes) release(p); return yes; }
void reacquire(uint8_t **p) { *p = acquire(); }
'''
BUFFER = 'NativeBuffer s_b = new NativeBuffer(32); '
VIEW = 'NativeView s_v = new NativeView(s_b, 10, 20); '
RESOURCE = 'NativeResource s_r = new NativeResource(acquire(), release); '
RVIEW = 'NativeView s_v = new NativeView(s_r, 10, 20); '


def run_command(command, cwd):
    status, text = support_run_command(command, cwd)
    # Fatal fixtures intentionally exit 1. Never mistake a sanitizer failure
    # during their cleanup for the expected fatal exit.
    if re.search(r"AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer|runtime error:", text):
        raise RuntimeError(f"Sanitizer failure: {command}\n{text}")
    return status, text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="native-view-") as directory:
        root = Path(directory)
        source, output = root / "program.meo", root / "program.c"
        header, provider, archive = root / "api.h", root / "api.c", root / "api.a"
        exe = root / ("program.exe" if os.name == "nt" else "program")
        probe = root / ("probe.exe" if os.name == "nt" else "probe")
        header.write_text(HEADER)
        provider.write_text(PROVIDER)

        def checked(command, cwd=root):
            status, text = run_command(command, cwd)
            if status:
                raise RuntimeError(f"{command}: {status}\n{text}")
            return text

        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            checked([cc, "-fPIC", "-c", provider, "-o", root / "api.o"])
            checked([find_archiver(cc), "rcs", archive, root / "api.o"])
        native_lib = archive
        if sys.platform == "darwin":
            native_lib = root / "libapi.dylib"
            checked([cc, "-dynamiclib", "-install_name", native_lib, provider, "-o", native_lib])

        def emit(body):
            source.write_text(DECL + body, encoding="utf-8")
            checked([compiler, "--emit-c", "--c-header", header, source, output])

        def build_probe(extra=(), fixture="allocation_probe.c"):
            flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_EXAMPLE_NATIVE_PROBE", *extra]
            if args.asan:
                flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g"]
            if os.name == "nt":
                build_windows_executable(compiler, probe, [input_path(fixture)],
                                         root, include_dirs=[root], extra_flags=flags)
            else:
                checked([cc, *flags, "-I", root, input_path(fixture), "-o", probe])

        success = '''exception Problem { int64 v_code; }
void thrown() { unsafe {
''' + RESOURCE + RVIEW + '''s_v[0] = 9; throw Problem(s_v[0]); } }
void movedThrow() { unsafe {
''' + RESOURCE + '''
try {
    NativeResource s_m = new NativeResource(transfer s_r);
    throw Problem(10);
} catch (Problem v_problem) { print(v_problem.v_code); print(s_r.isOpen()); }
finally { print(s_r.isOpen()); }
} }
void main() {
''' + BUFFER + VIEW + '''
NativeView s_other = new NativeView(s_b, 10, 1);
s_v[0] = 42; print(s_b[10]); print(s_other[0]); print(s_v.count());
s_b.resize(32); print(s_v[0]);
NativeView s_empty = new NativeView(s_b, 32, 0); print(s_empty.count());
s_b.resize(64); NativeView s_new = new NativeView(s_b, 10, 20); print(s_new[0]);
unsafe {
''' + RESOURCE + RVIEW.replace("s_v", "s_rv") + '''
s_rv[19] = 255; print(s_rv[19]); print(consume(transfer s_r, false)); print(s_rv[19]);
NativeResource s_moved = new NativeResource(transfer s_r);
print(s_r.isOpen()); print(s_moved.isOpen()); print(s_rv[19]);
print(consume(transfer s_moved, false)); print(s_rv[19]);
NativeResource s_again = new NativeResource(transfer s_moved);
print(s_moved.isOpen()); print(s_rv[19]);
s_again.close();
reacquire(s_r);
NativeView s_reopened = new NativeView(s_r, 0, 64); print(s_reopened[0]);
NativeResource s_c = new NativeResource(acquire_const(), release_const);
NativeView s_read = new NativeView(s_c, 0, 64); print(s_read[63]);
}
try { thrown(); } catch (Problem v_problem) { print(v_problem.v_code); }
movedThrow();
}
'''
        expected = "42\n42\n20\n42\n0\n42\n255\nfalse\n255\nfalse\ntrue\n255\nfalse\n255\nfalse\n255\n0\n0\n9\n10\nfalse\nfalse"
        emit(success)
        checked([compiler, "--c-header", header, "--native-lib", native_lib, source])
        assert checked([exe]) == expected
        build_probe(["-DMEO_COUNT_ATTEMPTS"])
        assert checked([probe]) == expected
        count = re.search(r"allocation attempts (\d+)", checked([probe, "count"]))
        if not count or not int(count[1]):
            raise RuntimeError("missing native view allocation count")
        allocations = int(count[1])
        for failure in range(1, allocations + 1):
            status, text = run_command([probe, failure], root)
            if status != 1 or not re.search(
                    r"MEO (object allocation|string allocation|native buffer allocation|weak reference allocation|"
                    r"weak reference|weak handle acquisition|exception storage) failed|"
                    r"MEO native view invalid|MEO native resource is closed", text):
                raise RuntimeError(f"Allocation {failure} failed cleanup: {status}\n{text}")

        faults = [
            BUFFER + VIEW + 'print(s_v[20]);',
            BUFFER + VIEW + 'print(s_v[-1]);',
            BUFFER + VIEW + 's_v[0] = 256;',
            BUFFER + VIEW + 's_b.resize(64); print(s_v[0]);',
            BUFFER + VIEW + 's_b.resize(1); s_b.resize(32); print(s_v[0]);',
            BUFFER + 'NativeView s_v = new NativeView(s_b, 33, 0);',
            BUFFER + 'NativeView s_v = new NativeView(s_b, 0, -1);',
            BUFFER + 'NativeView s_v = new NativeView(s_b, -1, 0);',
            BUFFER + 'NativeView s_v = new NativeView(s_b, 9223372036854775807, 1);',
            'NativeBuffer s_b = new NativeBuffer(0); NativeView s_v = new NativeView(s_b, 0, 0); print(s_v[0]);',
            'unsafe {' + RESOURCE + RVIEW + 's_r.close(); print(s_v[0]); }',
            'unsafe {' + RESOURCE + RVIEW + 'consume(transfer s_r, true); print(s_v[0]); }',
            'unsafe {' + RESOURCE + RVIEW + 's_r.close(); reacquire(s_r); print(s_v[0]); }',
            'unsafe {' + RESOURCE + RVIEW + 'consume(transfer s_r, true); reacquire(s_r); print(s_v[0]); }',
            'unsafe {' + RESOURCE + RVIEW + 'NativeResource s_m = new NativeResource(transfer s_r); s_m.close(); print(s_v[0]); }',
            'unsafe {' + RESOURCE + 'if (release_count() == 0) { s_r.close(); } ' + RVIEW + '}',
            'unsafe {' + RESOURCE + 'NativeView s_v = new NativeView(s_r, 9223372036854775807, 1); }',
            # Invalid store must fail before evaluating the RHS.
            BUFFER + VIEW + 's_v[20] = sideEffect();',
            # Fatal errors must bypass catch, while cleaning the owner/view.
            BUFFER + VIEW + 'try { print(s_v[20]); } catch (Problem v_p) { print(999); }',
        ]
        for number, body in enumerate(faults):
            emit('exception Problem { int64 v_code; } '
                 'int64 sideEffect() { print(999); return 1; } void main() {' + body + '}')
            build_probe()
            status, text = run_command([probe], root)
            if status != 1 or "MEO native view invalid" not in text or "999" in text:
                raise RuntimeError(f"Fault {number}: {status}\n{text}")
        emit('void main() { unsafe { NativeResource s_r = new NativeResource(acquire(), release); '
             'if (release_count() == 0) { s_r.close(); } NativeResource s_m = new NativeResource(transfer s_r); } }')
        build_probe()
        status, text = run_command([probe], root)
        if status != 1 or "MEO native resource is closed" not in text:
            raise RuntimeError(f"Closed move: {status}\n{text}")

        rejections = [
            ('export "C" int64 mutate(NativeBuffer s_data) { s_data.resize(1); return 1; } '
             'void main() {' + BUFFER + VIEW + 'NativeBuffer w_b = s_b; s_v[0] = mutate(w_b); }',
             "cannot forward a scoped buffer to a C export"),
            ('void f(NativeView w_v) {} void main() {}', "only as a strong local"),
            ('NativeView escape() {} void main() {}', "only as a strong local"),
            ('weak NativeView escape() {} void main() {}', "only as a strong local"),
            ('void main() { List<NativeView> s_values = new List<NativeView>(); }',
             "only as a strong local"),
            ('extern "C" void escape(NativeView v_view); void main() {}', "only as a strong local"),
            ('class Holder { NativeView e_v; } void main() {}', "only as a strong local"),
            ('class Holder { static NativeView s_v; } void main() {}', "only as a strong local"),
            ('void main() { NativeView w_v; }', "only as a strong local"),
            ('void main() {' + BUFFER + VIEW + 's_v.resize(1); }', "supports only"),
            ('void main() {' + BUFFER + VIEW + 'NativeView s_alias = new NativeView(s_v, 0, 1); }',
             "requires a strong NativeBuffer or NativeResource"),
            ('void main() {' + BUFFER + VIEW + 'for (int64 v_byte in s_v) {} }', "iteration is not supported"),
            ('alias Check = int64 Function(); void main() {' + BUFFER + VIEW +
             'Check s_f = () { return s_v[0]; }; }', "closure cannot capture strong owner"),
            ('void main() { unsafe { NativeResource s_r = new NativeResource(acquire_const(), release_const); '
             + RVIEW + 's_v[0] = 1; } }', "read-only NativeView"),
            ('void main() { unsafe { ' + BUFFER +
             'NativeResource s_r = new NativeResource(transfer s_b); } }', "move requires transfer"),
            ('void main() { unsafe { NativeResource s_c = new NativeResource(acquire_const(), release_const); '
             'NativeResource s_m = new NativeResource(transfer s_c); consume(transfer s_m, true); } }',
             "identical native pointee type and constness"),
            ('void main() { unsafe { ' + RESOURCE +
             'NativeResource s_m = new NativeResource(s_r); } }', "constructor expects"),
            # A native extent declaration cannot be made outside unsafe.
            ('void main() { NativeResource s_r = new NativeResource(null, release); ' + RVIEW + '}',
             "requires an unsafe block"),
        ]
        for body, error in rejections:
            source.write_text(DECL + body, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if not status or error not in text:
                raise RuntimeError(f"Expected rejection {error}: {status}\n{text}")
        emit("void main() {}")
        build_probe(fixture="native_view_runtime_probe.c")
        checked([probe])
        for mode in range(1, 8):
            status, text = run_command([probe, mode], root)
            if status != 1 or "MEO native view invalid" not in text:
                raise RuntimeError(f"Runtime identity mode {mode}: {status}\n{text}")
        for mode in range(8, 11):
            status, text = run_command([probe, mode], root)
            if not status or "MEO runtime invariant failed: object has multiple strong owners" not in text:
                raise RuntimeError(f"Duplicate owner mode {mode}: {status}\n{text}")
        for mode in (11, 12):
            status, text = run_command([probe, mode], root)
            if not status or "MEO runtime invariant failed: object unreachable from ownership roots" not in text:
                raise RuntimeError(f"Ownership tree mode {mode}: {status}\n{text}")
        # Actual standalone library entry points: fatal poisoning is context-local,
        # outputs remain untouched, and destroy is safe after the fatal unwind.
        package = root / "views"
        module = package / "src" / "views"
        module.mkdir(parents=True)
        shutil.copy2(header, package / header.name)
        packaged_lib = package / native_lib.name
        if sys.platform == "darwin":
            checked([cc, "-dynamiclib", "-install_name", packaged_lib,
                     provider, "-o", packaged_lib])
        else:
            shutil.copy2(native_lib, packaged_lib)
        (package / "meo.toml").write_text(
            "[package]\nname = 'views'\nkind = 'library'\n"
            f"[native]\nheaders = ['api.h']\nlibraries = ['{packaged_lib.name}']\n")
        (module / "lib.meo").write_text('module views;\n' + DECL + '''
class ResourceHolder { NativeResource<release> e_value; }
NativeResource<release> internal_make() { unsafe {
    NativeResource s_value = new NativeResource(acquire(), release);
    return transfer s_value;
} }
export "C" int64 read(bool v_bad) {
    NativeBuffer s_b = new NativeBuffer(1);
    NativeView s_v = new NativeView(s_b, 0, 1);
    s_v[0] = 11;
    if (v_bad) { s_b.resize(2); }
    return s_v[0];
}
export "C" int64 native_read(bool v_bad) { unsafe {
    NativeResource s_r = new NativeResource(transfer internal_make());
    NativeView s_v = new NativeView(s_r, 0, 64);
    s_v[0] = 23;
    ResourceHolder s_holder = new ResourceHolder();
    s_holder.e_value = transfer s_r;
    if (v_bad) { return s_v[64]; }
    return s_v[0];
} }
export "C" int64 closes() { unsafe { return release_count(); } }
''')
        bundle = Path(checked([compiler, "build"], package).splitlines()[-1])
        library_name = ("views.dll" if os.name == "nt" else
                        "libviews.dylib" if sys.platform == "darwin" else "libviews.so")
        library = ctypes.CDLL(str(bundle / library_name))
        create = library.meo_p5_views_context_create
        destroy = library.meo_p5_views_context_destroy
        read = library.meo_p5_views_read
        native_read = library.meo_p5_views_native_read
        closes = library.meo_p5_views_closes
        create.argtypes = [ctypes.POINTER(ctypes.c_void_p)]
        destroy.argtypes = [ctypes.c_void_p]
        read.argtypes = [ctypes.c_void_p, ctypes.c_bool, ctypes.POINTER(ctypes.c_int64)]
        native_read.argtypes = read.argtypes
        closes.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
        a, b = ctypes.c_void_p(), ctypes.c_void_p()
        assert create(ctypes.byref(a)) == 0 and create(ctypes.byref(b)) == 0
        result = ctypes.c_int64(123)
        assert read(a, True, ctypes.byref(result)) == 7 and result.value == 123  # MEO_FATAL
        assert read(a, False, ctypes.byref(result)) == 4 and result.value == 123  # MEO_FAILED
        assert read(b, False, ctypes.byref(result)) == 0 and result.value == 11
        c = ctypes.c_void_p()
        assert create(ctypes.byref(c)) == 0
        result.value = 123
        assert native_read(c, True, ctypes.byref(result)) == 7 and result.value == 123
        assert native_read(c, False, ctypes.byref(result)) == 4 and result.value == 123
        assert closes(b, ctypes.byref(result)) == 0 and result.value == 1
        assert native_read(b, False, ctypes.byref(result)) == 0 and result.value == 23
        assert closes(b, ctypes.byref(result)) == 0 and result.value == 2
        assert destroy(a) == 0 and destroy(b) == 0 and destroy(c) == 0
        # Release the DLL before TemporaryDirectory cleanup on Windows.
        if os.name == "nt":
            import _ctypes
            _ctypes.FreeLibrary(library._handle)
        print(f"Native views: success, {allocations} allocation failures, "
              f"{len(faults)} fatals, {len(rejections)} rejections, runtime identity and library contexts"
              + (" (ASan/UBSan)" if args.asan else ""))


if __name__ == "__main__":
    main()
