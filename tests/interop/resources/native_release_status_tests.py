#!/usr/bin/env python3
"""Status release: raw result, cleanup, diagnostics, and allocation failures."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

from tests.support.test_support import (allocation_sites, build_windows_coff_archive, build_windows_executable,
                          find_archiver, run_command)

FIXTURES = TESTS
DECL = "import std.console { print }; " + '''
extern "C" NativePtr open_handle(c_int statusValue);
extern "C" c_int close_handle(c_release_if_nonzero NativePtr handleValue);
extern "C" c_owned c_int open_typed(c_int statusValue);
extern "C" const c_owned c_int open_const(c_int statusValue);
extern "C" c_int close_typed(c_release_if_nonzero c_inout c_int handleValue);
extern "C" c_int close_const(c_release_if_nonzero c_in c_int handleValue);
extern "C" c_int close_count();
extern "C" bool take_typed(c_take_if_true c_int handleValue, bool take);
extern "C" void make_typed(c_owned_out c_int handleValue);
'''
HEADER = '''
void *open_handle(int);
int close_handle(void *);
int *open_typed(int);
const int *open_const(int);
int close_typed(int *);
int close_const(const int *);
int close_count(void);
void forbid_allocations(void);
void verify_allocations(void);
_Bool take_typed(int *, _Bool);
void make_typed(int **);
'''
PROVIDER = '''
#include "api.h"
#include <stdlib.h>
static int slots[100], used[100];
static int releases;
#ifdef MEO_EXAMPLE_NATIVE_PROBE
static unsigned cleanup_attempts;
void forbid_allocations(void) {
    cleanup_attempts = attempts;
    fail_at = attempts + 1; fail_continuously = 1;
}
void verify_allocations(void) {
    if (attempts != cleanup_attempts) abort();
    fail_at = fail_continuously = 0;
}
static void check_native_handles(void) {
    for (int i = 0; i < 100; ++i) if (used[i]) {
        fputs("native handle leaked\\n", stderr); _Exit(98);
    }
}
#endif
int close_count(void) { return releases; }
void *open_handle(int status) {
#ifdef MEO_EXAMPLE_NATIVE_PROBE
    static int registered;
    if (!registered) { if (atexit(check_native_handles)) abort(); registered = 1; }
#endif
    for (int i = 0; i < 100; ++i) if (!used[i]) {
        used[i] = 1; slots[i] = status; return &slots[i];
    }
    abort();
}
int close_handle(void *p) {
    for (int i = 0; i < 100; ++i) if (p == &slots[i] && used[i]) {
        used[i] = 0; ++releases; return slots[i];
    }
    abort();
}
int *open_typed(int status) { return open_handle(status); }
const int *open_const(int status) { return open_handle(status); }
int close_typed(int *p) { return close_handle(p); }
int close_const(const int *p) { return close_handle((void *)p); }
_Bool take_typed(int *p, _Bool take) { if (take) close_typed(p); return take; }
void make_typed(int **p) { *p = open_typed(0); }
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    parser.add_argument("--no-sockets", action="store_true", help="omit the separate POSIX socket-pair probe")
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="native-release-") as directory:
        root = Path(directory)
        source, output = root / "program.meo", root / "program.c"
        header, provider = root / "api.h", root / "api.c"
        probe = root / ("probe.exe" if os.name == "nt" else "probe")
        header.write_text(HEADER)
        provider.write_text(PROVIDER)

        def run(command):
            return run_command(command, root)

        def emit(program, unit=source):
            unit.write_text(program, encoding="utf-8")
            status, text = run([compiler, "--emit-c", "--c-header", header, unit, output])
            if status:
                raise RuntimeError(f"emit failed: {text}")

        def build(program):
            emit(program)
            flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_EXAMPLE_NATIVE_PROBE", "-DMEO_COUNT_ATTEMPTS"]
            if args.asan:
                flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
            if os.name == "nt":
                build_windows_executable(compiler, probe, [FIXTURES / "memory/allocations/providers/allocation_probe.c"],
                                         root, include_dirs=[root], extra_flags=flags)
            else:
                status, text = run([cc, *flags, "-I", root, FIXTURES / "memory/allocations/providers/allocation_probe.c", "-o", probe])
                if status:
                    raise RuntimeError(f"C build failed: {text}")

        normal = DECL + '''
void main() { unsafe {
    own NativeResource zero = new NativeResource(open_handle(0), close_handle);
    int64? zeroValue = zero.close(); print(zeroValue ?? 99);
    print(zero.close() == null);
    own NativeResource badOwner = new NativeResource(open_handle(-42), close_handle);
    int64? badValue = badOwner.close(); print(badValue ?? 99);
    print(badOwner.close() == null);
    own NativeResource closedOwner = new NativeResource(null, close_handle);
    print(closedOwner.close() == null);
    own NativeResource t = new NativeResource(open_typed(23), close_typed);
    own NativeResource t_moved = new NativeResource(transfer t);
    print(t_moved.close() ?? 99);
    own NativeResource cOwner = new NativeResource(open_const(0), close_const);
    own NativeResource c_moved = new NativeResource(transfer cOwner);
    print(c_moved.close() ?? 99);
    own NativeResource minOwner = new NativeResource(open_handle(-2147483648), close_handle);
    print(minOwner.close() ?? 99);
    own NativeResource maxOwner = new NativeResource(open_handle(2147483647), close_handle);
    print(maxOwner.close() ?? 99);
    own NativeResource t2 = new NativeResource(open_typed(9), close_typed);
    own NativeView viewOwner = new NativeView(t2, 0, 1);
    own NativeResource t2_moved = new NativeResource(transfer t2);
    print(take_typed(transfer t2_moved, false)); print(viewOwner.count());
    print(take_typed(transfer t2_moved, true)); print(t2.close() == null);
    make_typed(t2); print(t2.close() ?? 99);
    own NativeResource aOwner = new NativeResource(open_handle(1), close_handle);
    own NativeResource bOwner = new NativeResource(open_handle(2), close_handle);
    own NativeResource ok = new NativeResource(open_handle(0), close_handle);
} unsafe { print(close_count()); } }
'''
        build(normal)
        code = output.read_text(encoding="utf-8")
        if "#if INT_MAX > INT64_MAX || INT_MIN < INT64_MIN" not in code:
            raise RuntimeError("missing target C int width guard")
        status, text = run([probe])
        lines = [line for line in text.splitlines() if line != "MEO native resource release failed"]
        expected = ["0", "true", "-42", "true", "true", "23", "0", "-2147483648",
                    "2147483647", "false", "1", "true", "true", "0", "11"]
        if status or text.count("MEO native resource release failed") != 2 or lines != expected:
            raise RuntimeError(f"normal release: {status}\n{text}")
        if os.name != "nt":
            process = subprocess.Popen([str(probe)], cwd=root, stdout=subprocess.DEVNULL,
                                       stderr=subprocess.PIPE)
            process.stderr.close()
            if process.wait(timeout=30) != 0:
                raise RuntimeError("broken stderr pipe interrupted cleanup")
        for failure in allocation_sites(probe, root):
            status, text = run([probe, failure])
            if status != 1 or not re.search(r"allocation|weak handle acquisition", text) or re.search(
                    r"live allocation|double free|AddressSanitizer|runtime error:", text):
                raise RuntimeError(f"allocation {failure}: {status}\n{text}")

        fault = DECL + '''
void main() { unsafe {
    own NativeResource aOwner = new NativeResource(open_handle(1), close_handle);
    own NativeResource bOwner = new NativeResource(open_handle(2), close_handle);
    own NativeView v = new NativeView(aOwner, 0, 1);
    aOwner.close(); print(v[0]);
} }
'''
        build(fault)
        status, text = run([probe])
        if status != 1 or "MEO native view invalid" not in text or text.count("release failed") != 1:
            raise RuntimeError(f"fatal cleanup: {status}\n{text}")
        thrown = DECL + '''
exception Problem { int64 codeValue; }
void f() { unsafe {
    own NativeResource aOwner = new NativeResource(open_handle(1), close_handle);
    own NativeResource bOwner = new NativeResource(open_handle(2), close_handle);
    throw Problem(77);
} }
void main() { try { f(); } catch (Problem p) { print(p.codeValue); } }
'''
        build(thrown)
        status, text = run([probe])
        if status or "77" not in text or text.count("release failed") != 2:
            raise RuntimeError(f"exception cleanup: {status}\n{text}")
        # A failing dependent is consumed once, before its provider. Neither
        # replacement nor mandatory unwinding may allocate or retry a close.
        composite = DECL + """
class Pair {
    embed NativeResource<close_typed> base;
    embed NativeResource<close_typed> leafChild dependsOn base;
    constructor() { unsafe {
        own NativeResource parentOwner = new NativeResource(open_typed(11), close_typed);
        own NativeResource childOwner = new NativeResource(open_typed(-13), close_typed);
        this.base = transfer parentOwner;
        this.leafChild = transfer childOwner;
    } }
}
"""
        build(composite + """
extern "C" void forbid_allocations();
extern "C" void verify_allocations();
void check() { unsafe {
    own Pair pairOwner = new Pair();
    own NativeResource next = new NativeResource(open_typed(15), close_typed);
    forbid_allocations();
    pairOwner.leafChild = transfer next;
} }
void main() { unsafe {
    check();
    verify_allocations();
    print(close_count());
    own Pair pairOwner = new Pair();
    print(pairOwner.leafChild.close() ?? 0);
    print(pairOwner.leafChild.close() == null);
    print(pairOwner.base.close() ?? 0);
    print(close_count());
} }
""")
        status, text = run([probe])
        report = "MEO native resource release failed"
        if status or text.count(report) != 3 or [line for line in text.splitlines()
                if line != report] != ["3", "-13", "true", "11", "5"]:
            raise RuntimeError(f"composite release: {status}\n{text}")

        if not args.asan:
            build(composite + """
class Host { embed Task<void> taskChild; }
void main() {
    own Host host = new Host();
    host.taskChild = async {
        own Pair pairOwner = new Pair();
        try { yield(); print("unexpected"); }
        finally { print("cancelled"); }
    };
    yield();
    host.taskChild = null;
    yield();
    unsafe { print(close_count()); }
}
""")
            status, text = run([probe])
            if status or text.count(report) != 2 or [line for line in text.splitlines()
                    if line != report] != ["cancelled", "2"]:
                raise RuntimeError(f"cancelled release: {status}\n{text}")

        if os.name != "nt" and not args.no_sockets:
            # Exercise generated TCP and native cleanup using local socket pairs.
            module = root / "releaseprobe"
            module.mkdir()
            emit("""module releaseprobe;
import std.net as net;
void main() { own net.TcpListener listener = net.listen("127.0.0.1", 0); }
""", module / "main.meo")
            flags = ["-fsanitize=address,undefined"] if args.asan else []
            status, text = run([cc, *flags, "-DMEO_RUNTIME_VALIDATE", "-I", root,
                                FIXTURES / "distribution/release/providers/native_release_probe.c", "-pthread", "-lm", "-o", probe])
            if status:
                raise RuntimeError(text)
            status, text = run([probe])
            if status or text.count("MEO TCP close failed (code ") != 1 or text.count(report) != 1:
                raise RuntimeError(f"release probe: {status}\n{text}")
            reader, writer = os.pipe()
            os.close(reader)
            try:
                result = subprocess.run([probe], cwd=root, stderr=writer, timeout=30)
                if result.returncode:
                    raise RuntimeError("broken stderr interrupted release")
            finally:
                os.close(writer)
        # Header-backed typed prototypes must be checked by the target C compiler.
        header.write_text(HEADER.replace("int close_const(const int *);", "int close_const(int *);"))
        source.write_text(normal, encoding="utf-8")
        status, text = run([compiler, "--emit-c", "--c-header", header, source, output])
        if not status or "conflicting types" not in text:
            raise RuntimeError(f"const header mismatch was accepted: {text}")
        header.write_text(HEADER)
        rejections = [
            ('extern "C" void bad(c_release_if_nonzero NativePtr p);', "requires c_int result"),
            ('extern "C" c_int bad(c_release_if_nonzero NativePtr p, c_int xValue);', "exactly one"),
            ('extern "C" c_int bad(c_release_if_nonzero c_in c_int? p);', "non-nullable"),
            ('extern "C" c_int bad(c_release_if_zero NativePtr p);', "unsupported native release policy"),
            (DECL + ' void main() { unsafe { own NativeResource rOwner = new NativeResource(open_const(1), close_typed); } }', "matching pointer signature"),
            (DECL + ' void main() { unsafe { close_handle(null); } }', "only usable by NativeResource"),
            ('extern "C" c_int bad(c_release_if_nonzero NativePtr p); extern "C" c_int bad(NativePtr p);', "redeclared"),
        ]
        for declaration, expected in rejections:
            source.write_text(declaration + "\nvoid main() {}" if "void main()" not in declaration else declaration)
            status, text = run([compiler, "--emit-c", source, output])
            if not status or expected not in text:
                raise RuntimeError(f"expected {expected}: {status}\n{text}")
        # A poisoned library context retains its fatal outcome while all owners release.
        package = root / "pkg"
        module = package / "src" / "releasecheck"
        module.mkdir(parents=True)
        shutil.copy2(header, package / "api.h")
        library = package / ("libapi.dylib" if sys.platform == "darwin" else "api.a")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, library, root)
        elif sys.platform == "darwin":
            status, text = run([cc, "-dynamiclib", "-install_name", library, provider, "-o", library])
            if status:
                raise RuntimeError(text)
        else:
            status, text = run([cc, "-fPIC", "-c", provider, "-o", root / "api.o"])
            if not status:
                status, text = run([find_archiver(cc), "rcs", library, root / "api.o"])
            if status:
                raise RuntimeError(text)
        (package / "meo.toml").write_text(
            "[package]\nname = 'releasecheck'\nkind = 'library'\n"
            f"[native]\nheaders = ['api.h']\nlibraries = ['{library.name}']\n")
        (module / "lib.meo").write_text('module releasecheck;\n' + DECL + '''
export "C" int64 fatal() { unsafe {
    own NativeResource aOwner = new NativeResource(open_handle(1), close_handle);
    own NativeResource bOwner = new NativeResource(open_handle(2), close_handle);
    own NativeView v = new NativeView(aOwner, 0, 1);
    return v[1];
} }
export "C" int64 count() { unsafe { return close_count(); } }
''')
        status, text = run_command([compiler, "build"], package)
        if status:
            raise RuntimeError(f"library build: {text}")
        bundle = Path(text.splitlines()[-1])
        library_name = ("releasecheck.dll" if os.name == "nt" else
                        "libreleasecheck.dylib" if sys.platform == "darwin" else "libreleasecheck.so")
        script = '''
import ctypes, sys
lib = ctypes.CDLL(sys.argv[1])
create = lib.meo_p12_releasecheck_context_create
destroy = lib.meo_p12_releasecheck_context_destroy
fatal = lib.meo_p12_releasecheck_fatal
count = lib.meo_p12_releasecheck_count
create.argtypes = [ctypes.POINTER(ctypes.c_void_p)]
destroy.argtypes = [ctypes.c_void_p]
fatal.argtypes = count.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
a, b = ctypes.c_void_p(), ctypes.c_void_p()
assert create(ctypes.byref(a)) == 0 and create(ctypes.byref(b)) == 0
value = ctypes.c_int64(123)
assert fatal(a, ctypes.byref(value)) == 7 and value.value == 123
assert count(a, ctypes.byref(value)) == 4 and value.value == 123
assert count(b, ctypes.byref(value)) == 0 and value.value == 2
assert destroy(a) == 0 and destroy(b) == 0
'''
        result = subprocess.run([sys.executable, "-c", script, str(bundle / library_name)],
                                cwd=root, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True)
        if result.returncode or result.stdout.count("MEO native resource release failed") != 2:
            raise RuntimeError(f"library cleanup: {result.returncode}\n{result.stdout}")
        print(f"Native status releases: normal, fatal, exception, library, header, {failure} allocation failures, {len(rejections)} rejections")


if __name__ == "__main__":
    main()
