"""Run the shared allocation sweep and optionally stage its portable unit for Windows."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import shutil
import tempfile
from tests.integration.mobile.mobile import build, run, ROOT, SAMPLE


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--stage", type=Path, help="save the Linux fixture in a fresh directory")
    parser.add_argument("--unit", type=Path, help="Windows only, use the staged Linux fixture")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    win = os.name == "nt"
    if win != bool(args.unit) or (win and args.stage):
        parser.error("Windows requires --unit. Use --stage on the Linux build host.")
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp).resolve()
        bundle = build(compiler, work, not win)
        fixtures = ROOT / "tests"
        if win:
            # Keep the Windows driver and its isolated toolchain intact.
            if (bundle / "shared.h").read_text() != (args.unit / "shared.h").read_text():
                raise RuntimeError("staged fixture has a different public header")
            shutil.copyfile(args.unit / "unit.c", work / "program.c")
            cc = compiler.parent / "llvm/bin/clang.exe"
            run(cc, "--no-default-config", "--target=x86_64-w64-windows-gnu",
                "--sysroot=" + str(compiler.parent / "mingw"),
                "--ld-path=" + str(cc.with_name("ld.lld.exe")), "-rtlib=libgcc", "-static",
                "-I", work, "-I", bundle, fixtures / "memory/allocations/providers/shared_ledger.c",
                fixtures / "integration/mobile/providers/shared_fault.c", "-o", "check.exe", cwd=work)
            print(run(work / "check.exe", cwd=work))
            return
        (work / "unit.c").rename(work / "program.c")
        cc = "/usr/bin/clang"
        flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-I", work, "-I", bundle]
        run(cc, *flags, "-c",
            fixtures / "memory/allocations/providers/shared_ledger.c", "-o", "probe.o", cwd=work)
        run("ar", "rcs", "libprobe.a", "probe.o", cwd=work)
        for test in [SAMPLE / "consumer.c", fixtures / "integration/mobile/providers/shared_fault.c"]:
            run(cc, *flags, test, "libprobe.a", "-lm", "-lpthread", "-o", "check", cwd=work)
            print(run(work / "check", cwd=work))
        if args.stage:
            args.stage.mkdir()
            shutil.copyfile(work / "program.c", args.stage / "unit.c")
            shutil.copyfile(bundle / "shared.h", args.stage / "shared.h")


if __name__ == "__main__":
    main()
