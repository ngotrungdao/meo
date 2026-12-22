"""Exercise the source-only provider snapshot using the target C preprocessor."""
import argparse
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import embed_basic


def check(cc):
    os_name = "windows" if os.name == "nt" else "macos" if sys.platform == "darwin" else "linux"
    arch = "arm64" if platform.machine().lower() in ("arm64", "aarch64") else "x86_64"
    target = f"{os_name}-{arch}"
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        pkg = root / "stdlib/sample"
        (pkg / os_name).mkdir(parents=True)
        (pkg / target).mkdir()
        (pkg / "vo4.toml").write_text(
            '[native]\nsources = [\n "base.h", "{os}/host.h", "{target}/leaf.h",\n]\n')
        (pkg / "base.h").write_text("#define BASE 40\n")
        (pkg / os_name / "host.h").write_text("#define HOST (BASE + 1)\n")
        (pkg / target / "leaf.h").write_text("static int result(void) {return HOST+1;}\n")
        for name in ("text", "textcase"):
            stub = root / "stdlib" / name
            stub.mkdir()
            (stub / "vo4.toml").write_text('[native]\nsources=["shared.h"]\n[native.select]\n"shared.h"=["sample"]\n')
        saved = embed_basic.ROOT
        try:
            embed_basic.ROOT = root
            snapshot = embed_basic.render()
        finally:
            embed_basic.ROOT = saved
        prefix = '#include <stdio.h>\n#define STD_SAMPLE 0\n#define STD_PACKAGE_COUNT 1\ntypedef struct {const char *a,*b;} Vo4Source;\n'
        (root / "snapshot.c").write_text(prefix + snapshot +
            'int main(void) {return fputs(embedded_includes[0],stdout)<0;}\n')
        exe = root / ("test.exe" if os.name == "nt" else "test")
        def compile_c(name):
            subprocess.run([cc, "-std=c99", "-I", root / "stdlib", root / name, "-o", exe], check=True)
        compile_c("snapshot.c")
        (root / "app.c").write_bytes(subprocess.check_output([exe]) +
            b'int main(void) {return result()!=42;}\n')
        compile_c("app.c")
        subprocess.run([exe], check=True)
        print("PASS embedded manifest, ordered includes and target selection", target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", required=True)
    check(parser.parse_args().cc)
