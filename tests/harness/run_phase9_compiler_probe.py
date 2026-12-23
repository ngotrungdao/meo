"""Sweep compiler allocations and repeated source builds for string resolution."""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from compiler_sources import sources


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--positive", type=Path,
                        help="Override the accepted resolver-free fixture")
    parser.add_argument("--run-generated", action="store_true",
                        help="Compile and run the final resolver-free generated C")
    args = parser.parse_args()
    fixtures = ROOT / "tests/fixtures"
    units = [path for group in ("core", "sema", "frontend", "codegen")
             for path in sources(group)]
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory).resolve()
        shutil.copyfile(fixtures / "compiler_cleanup_probe.h",
                        root / "compiler_cleanup_probe.h")
        probe = root / "compiler-probe.exe"
        includes = [ROOT / "compiler/include", ROOT / "compiler/src",
                    ROOT / "compiler/src/driver", ROOT / "compiler/runtime",
                    ROOT / "third_party/tomlc17", root]
        command = [args.cc.resolve(), "-std=c99", "-DCOMPILER_PROBE"]
        for path in includes:
            command.extend(["-I", path])
        command.extend([fixtures / "allocation_probe.c", *units, "-lm"])
        if sys.platform == "darwin":
            command.append("-liconv")
        command.extend(["-o", probe])
        subprocess.run([str(part) for part in command], cwd=root, check=True)
        result = subprocess.run(
            [str(probe), str(args.positive.resolve() if args.positive else fixtures / "phase9_resolution_compiler.vo4"),
             str(fixtures / "reject_generic_inference.vo4"),
             str(fixtures / "reject_generic_inference_conflict.vo4")],
            cwd=root, capture_output=True, text=True, timeout=120)
        if result.returncode or "PASS compiler arena cleanup after diagnostics and " not in result.stdout:
            raise RuntimeError(f"compiler probe failed ({result.returncode})\n"
                               f"{result.stdout}\n{result.stderr}")
        print(result.stdout.strip())
        if args.run_generated:
            generated = root / "compiler-output.c"
            executable = root / "resolver-free-check"
            compiled = subprocess.run([args.cc.resolve(), "-std=c99", "-I", ROOT / "stdlib",
                                       generated, "-lm", "-o", executable],
                                      capture_output=True, text=True)
            if compiled.returncode:
                raise RuntimeError(compiled.stderr)
            subprocess.run([executable], check=True, capture_output=True, text=True)
            print("PASS resolver-free generated C")


if __name__ == "__main__":
    main()
