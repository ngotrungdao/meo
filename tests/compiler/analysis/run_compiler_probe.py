"""Sweep compiler allocations and repeated source builds for string resolution."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import shutil
import subprocess
import sys
import tempfile

ROOT = TESTS.parent
from compiler_sources import sources


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--winsock", action="store_true",
                        help="Link Winsock for Windows TCP callers")
    parser.add_argument("--positive", type=Path,
                        help="Override the accepted resolver-free fixture")
    parser.add_argument("--negative", type=Path, action="append", default=[])
    parser.add_argument("--run-generated", action="store_true",
                        help="Compile and run the final resolver-free generated C")
    parser.add_argument("--require-helper", nargs="+", default=[])
    parser.add_argument("--omit-helper", nargs="+", default=[])
    args = parser.parse_args()
    if (args.require_helper or args.omit_helper) and not args.run_generated:
        parser.error("helper checks require --run-generated and Clang")
    fixtures = ROOT / "tests"
    units = [path for group in ("core", "sema", "frontend", "codegen")
             for path in sources(group)]
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory).resolve()
        shutil.copyfile(fixtures / "memory/allocations/providers/compiler_cleanup_probe.h",
                        root / "compiler_cleanup_probe.h")
        probe = root / "compiler-probe.exe"
        includes = [ROOT / "compiler/include", ROOT / "compiler/src", ROOT / "compiler/src/core",
                    ROOT / "driver", ROOT / "runtime",
                    ROOT / "third_party/tomlc17", root]
        command = [args.cc.resolve(), "-std=c99", "-DCOMPILER_PROBE"]
        if sys.platform == "win32" and (args.cc.resolve().parents[2] / "mingw").is_dir():
            dist = args.cc.resolve().parents[2]
            command.extend(["--no-default-config", "--target=x86_64-w64-windows-gnu",
                            "--sysroot=" + str(dist / "mingw"), "--ld-path=" + str(dist / "llvm/bin/ld.lld.exe"),
                            "-rtlib=libgcc", "-static"])
        for path in includes:
            command.extend(["-I", path])
        command.extend([fixtures / "memory/allocations/providers/allocation_probe.c", *units, "-lm"])
        if sys.platform == "darwin":
            command.append("-liconv")
        command.extend(["-o", probe])
        subprocess.run([str(part) for part in command], cwd=root, check=True)
        # Exercise parser arena teardown with a dead source provider. A
        # failed block must leave no owner registration for the next build.
        ready = root / "signal.meo"
        invalid = root / "invalid.meo"
        sample = (fixtures / "concurrency/tasks/runtime/ready_source.meo").read_text() + """
exception Failure { string labelValue; int64 codeValue; }
void raiseRuntimeError(string labelValue, int64 detail) { throw Failure(labelValue, detail); }
void main() {}
"""
        ready.write_text(sample)
        invalid.write_text(sample.replace("query Signal", "query Missing"))
        subprocess.run([probe, ready, invalid], cwd=root, check=True, timeout=120)
        result = subprocess.run(
            [str(probe), str(args.positive.resolve() if args.positive else fixtures / "compiler/analysis/runtime/phase9_resolution_compiler.meo"),
             str(fixtures / "language/generics/invalid/reject_generic_inference.meo"),
             str(fixtures / "language/generics/invalid/reject_generic_inference_conflict.meo"), *(str(p.resolve()) for p in args.negative)],
            cwd=root, capture_output=True, text=True, timeout=120)
        if result.returncode or "PASS compiler arena cleanup after diagnostics and " not in result.stdout:
            raise RuntimeError(f"compiler probe failed ({result.returncode})\n"
                               f"{result.stdout}\n{result.stderr}")
        print(result.stdout.strip())
        if args.run_generated:
            generated = root / "compiler-output.c"
            executable = root / "resolver-free-check"
            if args.require_helper or args.omit_helper:
                # The resolver-free path includes headers. Check actual definitions
                # emitted by the C compiler after target and static helper selection.
                ir = root / "generated.ll"
                subprocess.run([args.cc.resolve(), "-std=c99", "-I", ROOT / "stdlib",
                                "-O0", "-S", "-emit-llvm", generated, "-o", ir], check=True)
                definitions = {line.split("@", 1)[1].split("(", 1)[0]
                               for line in ir.read_text(encoding="utf-8").splitlines()
                               if line.startswith("define ") and "@" in line}
                missing = set(args.require_helper) - definitions
                unexpected = set(args.omit_helper) & definitions
                assert not missing and not unexpected, (missing, unexpected)
                print("PASS resolver-free helper selection")
            libs = ["-lws2_32"] if sys.platform == "win32" and args.winsock else []
            compiled = subprocess.run([args.cc.resolve(), "-std=c99", "-I", ROOT / "stdlib",
                                       generated, "-lm", *libs, "-o", executable],
                                      capture_output=True, text=True)
            if compiled.returncode:
                raise RuntimeError(compiled.stderr)
            subprocess.run([executable], check=True, capture_output=True, text=True)
            print("PASS resolver-free generated C")


if __name__ == "__main__":
    main()
