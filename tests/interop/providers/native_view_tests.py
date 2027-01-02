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
extern "C" void release(c_inout uint8 p);
extern "C" void release_const(c_in uint8 p);
extern "C" bool consume(c_take_if_true uint8 p, bool yes);
extern "C" void reacquire(c_owned_out uint8 p);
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
BUFFER = 'own NativeBuffer bOwner = new NativeBuffer(32); '
VIEW = 'own NativeView v = new NativeView(bOwner, 10, 20); '
RESOURCE = 'own NativeResource rOwner = new NativeResource(acquire(), release); '
RVIEW = 'own NativeView v = new NativeView(rOwner, 10, 20); '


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

        success = '''exception Problem { int64 codeValue; }
void thrown() { unsafe {
''' + RESOURCE + RVIEW + '''v[0] = 9; throw Problem(v[0]); } }
void movedThrow() { unsafe {
''' + RESOURCE + '''
try {
    own NativeResource m = new NativeResource(transfer rOwner);
    throw Problem(10);
} catch (Problem problem) { print(problem.codeValue); print(rOwner.isOpen()); }
finally { print(rOwner.isOpen()); }
} }
void main() {
''' + BUFFER + VIEW + '''
own NativeView otherOwner = new NativeView(bOwner, 10, 1);
v[0] = 42; print(bOwner[10]); print(otherOwner[0]); print(v.count());
bOwner.resize(32); print(v[0]);
own NativeView emptyOwner = new NativeView(bOwner, 32, 0); print(emptyOwner.count());
bOwner.resize(64); own NativeView newOwner = new NativeView(bOwner, 10, 20); print(newOwner[0]);
unsafe {
''' + RESOURCE + RVIEW.replace("v", "rv") + '''
rv[19] = 255; print(rv[19]); print(consume(transfer rOwner, false)); print(rv[19]);
own NativeResource moved = new NativeResource(transfer rOwner);
print(rOwner.isOpen()); print(moved.isOpen()); print(rv[19]);
print(consume(transfer moved, false)); print(rv[19]);
own NativeResource againOwner = new NativeResource(transfer moved);
print(moved.isOpen()); print(rv[19]);
againOwner.close();
reacquire(rOwner);
own NativeView reopened = new NativeView(rOwner, 0, 64); print(reopened[0]);
own NativeResource cOwner = new NativeResource(acquire_const(), release_const);
own NativeView readOwner = new NativeView(cOwner, 0, 64); print(readOwner[63]);
}
try { thrown(); } catch (Problem problem) { print(problem.codeValue); }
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
            BUFFER + VIEW + 'print(v[20]);',
            BUFFER + VIEW + 'print(v[-1]);',
            BUFFER + VIEW + 'v[0] = 256;',
            BUFFER + VIEW + 'bOwner.resize(64); print(v[0]);',
            BUFFER + VIEW + 'bOwner.resize(1); bOwner.resize(32); print(v[0]);',
            BUFFER + 'own NativeView v = new NativeView(bOwner, 33, 0);',
            BUFFER + 'own NativeView v = new NativeView(bOwner, 0, -1);',
            BUFFER + 'own NativeView v = new NativeView(bOwner, -1, 0);',
            BUFFER + 'own NativeView v = new NativeView(bOwner, 9223372036854775807, 1);',
            'own NativeBuffer bOwner = new NativeBuffer(0); own NativeView v = new NativeView(bOwner, 0, 0); print(v[0]);',
            'unsafe {' + RESOURCE + RVIEW + 'rOwner.close(); print(v[0]); }',
            'unsafe {' + RESOURCE + RVIEW + 'consume(transfer rOwner, true); print(v[0]); }',
            'unsafe {' + RESOURCE + RVIEW + 'rOwner.close(); reacquire(rOwner); print(v[0]); }',
            'unsafe {' + RESOURCE + RVIEW + 'consume(transfer rOwner, true); reacquire(rOwner); print(v[0]); }',
            'unsafe {' + RESOURCE + RVIEW + 'own NativeResource m = new NativeResource(transfer rOwner); m.close(); print(v[0]); }',
            'unsafe {' + RESOURCE + 'if (release_count() == 0) { rOwner.close(); } ' + RVIEW + '}',
            'unsafe {' + RESOURCE + 'own NativeView v = new NativeView(rOwner, 9223372036854775807, 1); }',
            # Invalid store must fail before evaluating the RHS.
            BUFFER + VIEW + 'v[20] = sideEffect();',
            # Fatal errors must bypass catch, while cleaning the owner/view.
            BUFFER + VIEW + 'try { print(v[20]); } catch (Problem p) { print(999); }',
        ]
        for number, body in enumerate(faults):
            emit('exception Problem { int64 codeValue; } '
                 'int64 sideEffect() { print(999); return 1; } void main() {' + body + '}')
            build_probe()
            status, text = run_command([probe], root)
            if status != 1 or "MEO native view invalid" not in text or "999" in text:
                raise RuntimeError(f"Fault {number}: {status}\n{text}")
        emit('void main() { unsafe { own NativeResource rOwner = new NativeResource(acquire(), release); '
             'if (release_count() == 0) { rOwner.close(); } own NativeResource m = new NativeResource(transfer rOwner); } }')
        build_probe()
        status, text = run_command([probe], root)
        if status != 1 or "MEO native resource is closed" not in text:
            raise RuntimeError(f"Closed move: {status}\n{text}")

        rejections = [
            ('export "C" int64 mutate(own NativeBuffer dataOwner) { dataOwner.resize(1); return 1; } '
             'void main() {' + BUFFER + VIEW + 'weak NativeBuffer bView = bOwner; v[0] = mutate(bView); }',
             "cannot forward a scoped buffer to a C export"),
            ('void f(weak NativeView vView) {} void main() {}', "only as a strong local"),
            ('NativeView escape() {} void main() {}', "only as a strong local"),
            ('weak NativeView escape() {} void main() {}', "only as a strong local"),
            ('void main() { own List<NativeView> valuesOwner = new List<NativeView>(); }',
             "only as a strong local"),
            ('extern "C" void escape(NativeView view); void main() {}', "only as a strong local"),
            ('class Holder { embed NativeView vChild; } void main() {}', "only as a strong local"),
            ('class Holder { static own NativeView v; } void main() {}', "only as a strong local"),
            ('void main() { weak NativeView vView; }', "only as a strong local"),
            ('void main() {' + BUFFER + VIEW + 'v.resize(1); }', "supports only"),
            ('void main() {' + BUFFER + VIEW + 'own NativeView aliasOwner = new NativeView(v, 0, 1); }',
             "requires a strong NativeBuffer or NativeResource"),
            ('void main() {' + BUFFER + VIEW + 'for (int64 byteValue in v) {} }', "iteration is not supported"),
            ('alias Check = int64 Function(); void main() {' + BUFFER + VIEW +
             'own Check fOwner = () { return v[0]; }; }', "closure cannot capture strong owner"),
            ('void main() { unsafe { own NativeResource rOwner = new NativeResource(acquire_const(), release_const); '
             + RVIEW + 'v[0] = 1; } }', "read-only NativeView"),
            ('void main() { unsafe { ' + BUFFER +
             'own NativeResource rOwner = new NativeResource(transfer bOwner); } }', "move requires transfer"),
            ('void main() { unsafe { own NativeResource cOwner = new NativeResource(acquire_const(), release_const); '
             'own NativeResource m = new NativeResource(transfer cOwner); consume(transfer m, true); } }',
             "identical native pointee type and constness"),
            ('void main() { unsafe { ' + RESOURCE +
             'own NativeResource m = new NativeResource(rOwner); } }', "constructor expects"),
            # A native extent declaration cannot be made outside unsafe.
            ('void main() { own NativeResource rOwner = new NativeResource(null, release); ' + RVIEW + '}',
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
class ResourceHolder { embed NativeResource<release> valueChild; }
NativeResource<release> internal_make() { unsafe {
    own NativeResource valueOwner = new NativeResource(acquire(), release);
    return transfer valueOwner;
} }
export "C" int64 read(bool badValue) {
    own NativeBuffer bOwner = new NativeBuffer(1);
    own NativeView v = new NativeView(bOwner, 0, 1);
    v[0] = 11;
    if (badValue) { bOwner.resize(2); }
    return v[0];
}
export "C" int64 native_read(bool badValue) { unsafe {
    own NativeResource rOwner = new NativeResource(transfer internal_make());
    own NativeView v = new NativeView(rOwner, 0, 64);
    v[0] = 23;
    own ResourceHolder holder = new ResourceHolder();
    holder.valueChild = transfer rOwner;
    if (badValue) { return v[64]; }
    return v[0];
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
