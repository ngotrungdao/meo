"""Check temporary unit lifetimes and restoration of previous link inputs."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import subprocess
import sys
import tempfile

ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--thin", action="store_true", help="also verify private arm64 archive packing")
    parser.add_argument("--llvm-ar", type=Path, help="also exercise a real GNU thin index from LLVM")
    args = parser.parse_args()
    cc = args.cc.resolve(strict=True)
    flags = ["-std=c99", "-I", ROOT / "driver", "-I", ROOT / "compiler/include",
             "-I", ROOT / "third_party/tomlc17"]
    libraries = []
    if os.name == "nt":
        flags += ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                  "--sysroot=" + str(cc.parents[2] / "mingw"), "-fuse-ld=lld", "-static"]
        libraries = ["-ladvapi32"]
    if sys.platform == "darwin":
        libraries = ["-liconv"]
    if args.sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                  "-fno-sanitize-recover=all"]
    with tempfile.TemporaryDirectory(prefix="meo contracts ") as folder:
        root = Path(folder).resolve()
        staging = root / "staging"
        staging.mkdir()
        env = dict(os.environ, TMP=str(staging), TEMP=str(staging), TMPDIR=str(staging))
        if args.sanitize:
            # Apple Clang's ASan aborts at startup if LeakSanitizer is requested.
            # The native probes also check their own allocation and staging ledgers.
            env["ASAN_OPTIONS"] = "detect_leaks=0" if sys.platform == "darwin" else "detect_leaks=1"

        def probe(name, *others):
            exe = root / (name + cc.suffix)
            subprocess.run([cc, *flags, input_path((name + ".c")),
                            *others, *libraries, "-o", exe], cwd=root, check=True, timeout=60)
            return exe

        if args.thin or args.llvm_ar:
            from tests.interop.projects.native_thin_fixture import thin_archive
            reader = probe("native_thin_probe", ROOT / "driver/native/macho64/native_macho_archive.c",
                           ROOT / "driver/common/native_symbols.c")
            entries = []
            for symbol in ("add", "unused"):
                obj = symbol + ".o"
                subprocess.run([cc, "--target=arm64-apple-macos11", "-x", "c", "-c", "-", "-o", obj],
                               input=f"int {symbol}(void) {{ return 42; }}", text=True, check=True,
                               cwd=root, env=env, timeout=30)
                entries.append((obj, (root / obj).read_bytes()))
            (root / "fixture.a").write_bytes(thin_archive(entries, symbols=[b"_add", b"_unused"]))
            from tests.interop.projects.native_project_tests import indexed_archive
            plan = probe("native_archive_probe")

            def checked(*args):
                result = subprocess.run(args, cwd=root, env=env, timeout=15, stderr=subprocess.PIPE)
                if result.returncode or b"Sanitizer" in result.stderr or b"runtime error:" in result.stderr:
                    raise RuntimeError((args, result.returncode, result.stderr[-2500:]))

            checked(plan, "fixture.a")
            checked(reader, "fixture.a")
            checked(probe("native_archive_capture_probe"))
            if any(staging.iterdir()) or (root / "capture.tmp").exists():
                raise RuntimeError("host archive staging file survived teardown")
            # Fifteen embedded frames plus the external root reaches the
            # exact depth limit. Fail every acquired level before reuse.
            nested = entries[0][1]
            for _ in range(15):
                nested = indexed_archive([nested], [(b"_add", 0)])
            (root / "inner.a").write_bytes(nested)
            (root / "nested.a").write_bytes(thin_archive(
                [("add.o", nested), entries[1]], symbols=[b"_add", b"_unused"]))
            checked(plan, "nested.a", "inner.a")
            if args.llvm_ar:
                subprocess.run([args.llvm_ar.resolve(strict=True), "--format=gnu", "rcsT", "real.a",
                                "add.o", "unused.o"], check=True, cwd=root, env=env, timeout=30)
                checked(reader, "real.a")
                from native_review import thin_members
                if thin_members((root / "real.a").read_bytes()) != [(n, len(b)) for n, b in entries]:
                    raise RuntimeError("real thin archive inventory disagrees with LLVM")

        for program in [probe("package_compile_probe"),
                        probe("source_build_probe", ROOT / "driver/common/source_build.c")]:
            subprocess.run([program], check=True, cwd=root, env=env, timeout=10)
        for name in ("api.h", "other.h", "lib.a", "unit.c", "peer.c"):
            (root / name).touch()
        (root / "inc").mkdir()
        phases = probe("linux_package_native_probe")

        def run(failure, mode="units"):
            # Use the ASCII relative root on Windows regardless of the temp path.
            result = subprocess.run([phases, ".", str(failure), mode], cwd=root,
                                    env=env, check=True, text=True, capture_output=True, timeout=10)
            status, attempts = map(int, result.stdout.split())
            if (status != int(not failure) or any(staging.iterdir()) or
                    (mode == "cleanup" and result.stderr.count("cannot remove staged validation header") != 1)):
                raise RuntimeError((failure, result, list(staging.iterdir())))
            return attempts

        total = run(0)
        for case in range(1, total + 1):
            run(case)
        run(0, "cleanup")
        if run(0) != total:
            raise RuntimeError("inconsistent native collection after rejection")
        print("PASS native plan, compile, link and borrowed state, two staged units, "
              f"{total} allocation failures, no live tracked allocations or staged files")


if __name__ == "__main__":
    main()
