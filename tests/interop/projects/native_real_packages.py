"""Run offline SQLite and zlib bindings with an extracted Meo installation.

Linux requires the local development packages, Windows uses bundled MinGW
and macOS requires physical system dylibs alongside the bundled SDK headers.
Only package-relative copies enter the projects. No host compiler is used.
"""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time

from tests.interop.providers.native_analysis_tests import open_diagnostics


SQLITE = '''module database;
import std.console { print };
extern "C" struct sqlite3;
extern "C" struct sqlite3_stmt;
extern "C" cstring sqlite3_libversion();
extern "C" c_int sqlite3_open(cstring pathValue, c_owned_out sqlite3 dbValue);
extern "C" c_int sqlite3_prepare_v2(c_inout sqlite3 dbValue, cstring sql,
    c_int bytesValue, c_owned_out sqlite3_stmt stmtValue, c_inout const c_ptr c_char? tail);
extern "C" c_int sqlite3_step(c_inout sqlite3_stmt stmtValue);
extern "C" c_int sqlite3_column_int(c_inout sqlite3_stmt stmtValue, c_int indexValue);
extern "C" c_int sqlite3_finalize(c_release_if_nonzero c_inout sqlite3_stmt stmtValue);
extern "C" c_int sqlite3_close_v2(c_release_if_nonzero c_inout sqlite3 dbValue);
extern "C" c_int sqlite3_shutdown();
extern "C" c_long_long sqlite3_memory_used();

public bool verify() {
    unsafe {
        print(sqlite3_libversion().copyUtf8Z(VERSION_BYTES));
        // Register every non-null output, even when open returns an error.
        own NativeResource db = new NativeResource(null, sqlite3_close_v2);
        if (sqlite3_open(":memory:", db) != 0 || !db.isOpen()) { return false; }
        own NativeResource stmt = new NativeResource(null, sqlite3_finalize);
        if (sqlite3_prepare_v2(db, "SELECT 6*7", -1, stmt, null) != 0 ||
            !stmt.isOpen()) { return false; }
        if (sqlite3_step(stmt) != 100) { return false; }
        print(sqlite3_column_int(stmt, 0));
        if (sqlite3_step(stmt) != 101) { return false; }
        print(stmt.close() ?? -1);
        if (stmt.close() != null) { return false; }
        if (sqlite3_prepare_v2(db, "SELECT FROM", -1, stmt, null) == 0 ||
            stmt.isOpen()) { return false; }
        print(db.close() ?? -1);
        if (db.close() != null) { return false; }
        print(sqlite3_shutdown());
        print(sqlite3_memory_used());
        return true;
    }
}
'''

ZLIB = '''module codec;
import std.console { print };
extern "C" cstring zlibVersion();
extern "C" c_unsigned_long crc32(c_unsigned_long crc,
    c_in uint8[] inValue, c_unsigned_int sizeValue);
extern "C" c_unsigned_long compressBound(c_unsigned_long sizeValue);
extern "C" c_int compress2(c_inout uint8[] outValue, c_inout c_unsigned_long sizeValue,
    c_in uint8[] inValue, c_unsigned_long lengthValue, c_int levelValue);
extern "C" c_int uncompress(c_inout uint8[] outValue, c_inout c_unsigned_long sizeValue,
    c_in uint8[] inValue, c_unsigned_long lengthValue);

public bool verify() {
    unsafe {
        print(zlibVersion().copyUtf8Z(VERSION_BYTES));
        own NativeBuffer inputOwner = new NativeBuffer(3);
        inputOwner[0] = 97;
        inputOwner[1] = 98;
        inputOwner[2] = 99;
        print(crc32(0, inputOwner, 3));
        own NativeBuffer compressed = new NativeBuffer(32);
        uint64 sizeValue = 32;
        if (compressBound(3) > sizeValue) { return false; }
        if (compress2(compressed, sizeValue, inputOwner, 3, 6) != 0 ||
            sizeValue == 0 || sizeValue > 32) { return false; }
        own NativeBuffer output = new NativeBuffer(3);
        uint64 lengthValue = 2;
        if (uncompress(output, lengthValue, compressed, sizeValue) != -5) { return false; }
        lengthValue = 3;
        if (uncompress(output, lengthValue, compressed, sizeValue) != 0 ||
            lengthValue != 3) { return false; }
        print(output.readUtf8(0, 3));
        return true;
    }
}
'''


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def check_real_packages(compiler, work, isolated, provider_root=Path("/")):
    """Use package-relative copies of the same target's installed development files."""
    target = (sys.platform, platform.machine().lower())
    mac = sys.platform == "darwin"
    if target == ("linux", "x86_64"):
        include, lib = provider_root / "usr/include", provider_root / "usr/lib/x86_64-linux-gnu"
    elif target in (("win32", "amd64"), ("win32", "x86_64")):
        include, lib = compiler.parent / "mingw/include", compiler.parent / "mingw/lib"
    elif target == ("darwin", "arm64"):
        include = compiler.parent / "llvm/sysroot/MacOSX.sdk/usr/include"
        lib = Path("/usr/lib")
    else:
        raise RuntimeError(f"unsupported host {target}")
    clang = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    if "MEO_CLANG" in isolated or not clang.is_file():
        raise RuntimeError("expected an extracted installation without MEO_CLANG")

    result = {"target": target, "compiler_sha256": digest(compiler), "packages": {}, "excluded": {}}
    for name, code, headers, stem, macro, expected in [
        ("database", SQLITE, ["sqlite3.h"], "libsqlite3", "SQLITE_VERSION",
         ["42", "0", "0", "0", "0"]),
        ("codec", ZLIB, ["zlib.h", "zconf.h"], "libz", "ZLIB_VERSION",
         ["891568578", "abc"]),
    ]:
        provider = lib / (stem + ".a")
        reason = None
        if mac:
            major = "0" if stem == "libsqlite3" else "1"
            provider = lib / (stem + ".dylib")
            if not provider.is_file():
                provider = lib / f"{stem}.{major}.dylib"
            if not provider.is_file():
                reason = f"no on-disk /usr/lib/{stem} dylib for Mach-O validation"
                if (include.parent / "lib" / (stem + ".tbd")).is_file():
                    reason += ", SDK supplies a .tbd linker stub"
            elif not all((include / h).is_file() for h in headers):
                reason = f"SDK lacks required headers {headers}"
        elif os.name == "nt" and stem == "libsqlite3" and not provider.is_file():
            reason = "bundled MinGW lacks a static SQLite archive"
        if reason:
            result["excluded"][stem] = reason
            print(f"SKIP {stem} on {sys.platform} ({reason})")
            continue
        archive = provider.name
        root = work / ("real-" + name)
        root.mkdir()
        app, package = root / "addapp", root / name

        def run(*args, cwd=app):
            completed = subprocess.run(args, cwd=cwd, env=isolated, timeout=120,
                                       text=True, capture_output=True, stdin=subprocess.DEVNULL)
            errors = [line for line in completed.stderr.splitlines()
                      if not (mac and line.endswith(": replacing existing signature"))]
            if completed.returncode or errors:
                raise RuntimeError(completed)
            return completed.stdout.splitlines()

        run(compiler, "create", "cli", "addapp", cwd=root)
        (package / "src" / name).mkdir(parents=True)
        for header in headers:
            shutil.copyfile(include / header, package / header)
        shutil.copyfile(provider, package / archive)
        declarations = (package / headers[0]).read_text(encoding="utf8")
        version = re.search(r'^#\s*define\s+' + macro + r'\s+"([^"]+)"', declarations, re.M)
        if not version:
            raise RuntimeError(f"{macro} missing from {headers[0]}")
        version = version.group(1)
        # Copy the static version string only through its terminating NUL.
        source = code.replace("VERSION_BYTES", str(len(version.encode("ascii")) + 1))
        api = package / "src" / name / "api.meo"
        api.write_text(source, encoding="utf8")
        (package / "meo.toml").write_text(
            f'[package]\nname = "{name}"\nkind = "library"\n\n[native]\n'
            f'headers = ["{headers[0]}"]\nlibraries = ["{archive}"]\n', encoding="utf8")
        with (app / "meo.toml").open("a", encoding="utf8") as manifest:
            manifest.write(f'\n[dependencies]\n{name} = {{path = "../{name}"}}\n')
        (app / "src/addapp/main.meo").write_text(
            f'module addapp;\nimport {name} as binding;\nvoid main() {{ if (!binding.verify()) {{ return; }} }}\n',
            encoding="utf8")
        (app / "src/addapp_test").mkdir()
        (app / "src/addapp_test/test.meo").write_text(
            f'module addapp_test;\nimport {name} as binding;\n'
            'public bool test_provider() { return binding.verify(); }\n', encoding="utf8")

        run(compiler, "check")
        diagnostics = open_diagnostics(compiler, app, isolated)
        if diagnostics:
            raise RuntimeError(diagnostics)
        start = time.monotonic()
        run(compiler, "build")
        elapsed = round((time.monotonic() - start) * 1000, 2)
        executable = app / "build" / ("addapp" + compiler.suffix)
        entry = dict(version=version, build_ms=elapsed, exe_bytes=executable.stat().st_size,
                     sha256=digest(executable), archive_sha256=digest(package / archive))
        output = run(compiler, "run")
        run(compiler, "build", "--debug")
        debug_output = run(app / "build/debug" / executable.name)
        if output != [version, *expected] or debug_output != output:
            raise RuntimeError((archive, version, expected, output, debug_output))
        tests = run(compiler, "test")
        if tests != [*output, "PASS addapp_test::test_provider", "PASS addapp_test",
                     "meo test: 1 passed, 0 failed"]:
            raise RuntimeError((archive, "test output", tests))

        # Build the binding as a standalone library only after exercising the
        # original dependency. Keep the native calls reachable from the export.
        with api.open("a", encoding="utf8") as module:
            module.write('\nexport "C" int64 provider_probe() {\n'
                         '    if (verify()) { return 1; }\n    return 0;\n}\n')
        bundle = Path(run(compiler, "build", cwd=package)[-1])
        library = bundle / (f"{name}.dll" if os.name == "nt" else
                            f"lib{name}.dylib" if mac else f"lib{name}.so")
        header = bundle / f"{name}.h"
        if (not bundle.parent.samefile(package / "build") or not library.stat().st_size or
                "provider_probe" not in header.read_text(encoding="utf8")):
            raise RuntimeError((archive, "bad library bundle", bundle))
        result["packages"][archive] = dict(entry, output=output, test_output=tests,
                                           library=library.name, library_bytes=library.stat().st_size,
                                           library_sha256=digest(library))
        print(f"PASS installed {archive} {version} check, LSP, release, debug, test, "
              f"{library.name}, {output[1:]}", flush=True)
    return result


if __name__ == "__main__":
    from tests.distribution.release.check_release_candidate import clean_env

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--provider-root", type=Path, default=Path("/"),
                        help="Linux directory containing extracted development packages under usr/")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo real bindings ") as directory:
        work = Path(directory).resolve()
        empty = work / "empty"
        empty.mkdir()
        env = clean_env(None)
        env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32" if os.name == "nt" else empty)
        for key in ("LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "DYLD_FRAMEWORK_PATH"):
            env.pop(key, None)
        evidence = check_real_packages(args.compiler.resolve(strict=True), work, env, args.provider_root.resolve())
        if args.report:
            args.report.write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf8")
