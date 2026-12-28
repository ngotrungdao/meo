"""Build the locked Meo author with its matching compiler."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "tools/bind"
WIN = os.name == "nt"
EXE = ".exe" if WIN else ""


def build_candidate(output, compiler, *, source=SRC / "meo"):
    """Build from locked Meo sources only, staging on the destination volume."""
    compiler = compiler.resolve(strict=True)
    output = output.absolute()
    if output.is_symlink() or output.resolve() == compiler:
        raise ValueError("invalid candidate destination")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent, prefix=".bind-build-") as temp:
        root = Path(temp)
        project = root / "bindtool"
        project.mkdir()
        for name in ("meo.toml", "meo.lock"):
            shutil.copyfile(source / name, project / name)
        shutil.copytree(source / "src", project / "src")
        subprocess.run([compiler, "build", "--locked", "--offline"], cwd=project, check=True)
        staged = root / ("meo-bind" + EXE)
        (project / "build" / ("bindtool" + EXE)).replace(staged)
        help_text = subprocess.check_output([staged, "--help"], cwd=root)
        if not all(word in help_text for word in (b"generate-package", b"verify-release", b"sample")):
            raise ValueError("unexpected candidate help")
        digest = hashlib.sha256(staged.read_bytes()).hexdigest()
        staged.replace(output)
        return digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "dist" / ("meo-bind" + EXE))
    parser.add_argument("--compiler", "--candidate-compiler", type=Path,
                        help="select the Meo driver (defaults to meo beside the output)")
    # Preserve explicit legacy invocations for reference reproductions.
    parser.add_argument("--clang", type=Path, help="build the historical C++ reference with this Clang")
    parser.add_argument("--development", type=Path, help="reuse the reference build objects")
    parser.add_argument("--sanitize", action="store_true", help="instrument the historical C++ reference")
    args = parser.parse_args()
    if args.clang or args.development or args.sanitize:
        if args.compiler:
            parser.error("reference build options cannot be combined with --compiler")
        from build_bind_reference import build
        clang = args.clang or (ROOT/"dist/llvm/bin/clang.exe" if WIN else Path(shutil.which("clang") or "/usr/bin/clang"))
        with tempfile.TemporaryDirectory() as folder:
            build(args.output.resolve(), clang.resolve(), (args.development or Path(folder)).resolve(),
                  bool(args.development), args.sanitize)
        return
    compiler = args.compiler or args.output.with_name("meo" + EXE)
    digest = build_candidate(args.output, compiler)
    if "GITHUB_OUTPUT" in os.environ and os.environ.get("GITHUB_ACTIONS") == "true":
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
            output.write("author_sha256=" + digest + "\n")


if __name__ == "__main__":
    main()
