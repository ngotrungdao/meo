"""Check scratch stream cleanup across successful and exceptional C exports."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from test_support import build_windows_coff_archive, build_windows_executable, find_archiver


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--leaks", action="store_true")
    args = parser.parse_args()
    example = Path(__file__).resolve().parents[2] / "examples" / "96_scratch_library"
    cc = args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="vo4-scratch-") as directory:
        root = Path(directory)
        for name in ("vo4.toml", "stream.c", "stream.h", "consumer.c"):
            shutil.copy2(example / name, root)
        shutil.copytree(example / "src", root / "src")
        if sys.platform == "win32":
            build_windows_coff_archive(args.compiler, root / "stream.c", root / "stream.native", root)
        elif sys.platform == "darwin":
            subprocess.run([cc, "-dynamiclib", "-install_name", root / "stream.native",
                            "stream.c", "-o", "stream.native"], cwd=root, check=True)
        else:
            subprocess.run([cc, "-fPIC", "-c", "stream.c"], cwd=root, check=True)
            subprocess.run([find_archiver(cc), "rcs", "stream.native", "stream.o"], cwd=root, check=True)
        output = subprocess.check_output([args.compiler.resolve(), "build"], cwd=root, text=True)
        bundle = Path(output.splitlines()[-1])
        if sys.platform == "win32":
            library = bundle / "scratch.dll"
            shutil.copy2(library, root)
            consumer = root / "consumer.exe"
            build_windows_executable(args.compiler, consumer,
                                     [Path(__file__).resolve().with_name("scratch_handles.c"), library],
                                     root, include_dirs=[root, bundle])
            subprocess.run([consumer], cwd=root, check=True)
            return
        import resource
        mac = sys.platform == "darwin"
        flags = ["-fsanitize=leak"] if args.leaks and not mac else []
        subprocess.run([cc, *flags, "consumer.c", "-I", bundle, "-L", bundle,
                        "-lscratch", f"-Wl,-rpath,{bundle}", "-o", "consumer"], cwd=root, check=True)
        # A leaked stream per exception would exhaust this limit before the
        # consumer finishes. Limit only this test process and its child.
        soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
        resource.setrlimit(resource.RLIMIT_NOFILE, (64 if soft == resource.RLIM_INFINITY
                                                   else min(soft, 64), hard))
        command = ["leaks", "--atExit", "--"] if args.leaks and mac else []
        subprocess.run([*command, root / "consumer"], cwd=root, check=True)


if __name__ == "__main__":
    main()
