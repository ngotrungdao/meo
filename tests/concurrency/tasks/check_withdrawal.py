"""Exercise deferred readiness cleanup with a fake provider and no live sockets."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
if not __package__:
    sys.path.append(str(TESTS.parent))

from tests.support.compiler import toolchain


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="withdraw readiness ") as temp:
        root = Path(temp)
        # The probe renames the generated entry and installs fake callbacks.
        source = TESTS / "language/modules/projects/tcp_async/main.meo"
        subprocess.run([compiler, "--emit-c", source, "program.c"], cwd=root, check=True)
        probe = Path(__file__).with_name("providers") / "readiness_withdraw_probe.c"
        exe = root / ("withdraw" + compiler.suffix)
        libs = ["-lws2_32"] if os.name == "nt" else ["-pthread", "-lm"]
        subprocess.run([*toolchain(compiler), "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root, probe, "-o", exe, *libs],
                       cwd=root, check=True)
        result = subprocess.run([exe], cwd=root, text=True, stdout=subprocess.PIPE,
                                check=True, timeout=30)
        if result.stdout.strip() != "PASS readiness withdrawal":
            raise RuntimeError(result.stdout)
        print(result.stdout.strip())


if __name__ == "__main__":
    main()
