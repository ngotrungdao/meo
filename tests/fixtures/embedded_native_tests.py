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
        (pkg / "meo.toml").write_text(
            '[native]\nsources = [\n "base.h", "{os}/host.h", "{target}/leaf.h",\n]\n')
        (pkg / "base.h").write_text("#define BASE 40\n")
        (pkg / os_name / "host.h").write_text("#define HOST (BASE + 1)\n")
        (pkg / target / "leaf.h").write_text("static int result(void) {return HOST+1;}\n")
        for name in ("text", "supportdata"):
            stub = root / "stdlib" / name
            stub.mkdir()
            (stub / "meo.toml").write_text('[native]\nsources=["shared.h"]\n[native.select]\n"shared.h"=["sample"]\n')
        with (root / "stdlib/text/meo.toml").open("a") as manifest:
            manifest.write('[dependencies]\nsupportdata = {path="../supportdata"}\n')
        saved = embed_basic.ROOT
        native = root / "stdlib/native"
        native.mkdir()
        (root / "stdlib/providers.toml").write_text(
            'version=1\nstdlib_revision=1\ndefaults="text"\nconversions="native"\n'
            '[providers]\nsample="all"\ntext="all"\nnative="all"\n')
        for name in ("sample", "text", "supportdata", "native"):
            folder = root / "stdlib" / name
            with (folder / "meo.toml").open("a") as manifest:
                manifest.write(f'[package]\nname="{name}"\nkind="library"\nstdlib_revision=1\n')
            entry = folder / "src" / name
            entry.mkdir(parents=True)
            (entry / (name + ".meo")).write_text(f"module {name};")
        (native / "conversions.toml").write_bytes((saved / "stdlib/native/conversions.toml").read_bytes())
        bindings = embed_basic.tomllib.loads((saved / "stdlib/default-bindings.toml").read_text(encoding="utf-8"))
        units = root / "stdlib/text/src/text"
        units.mkdir(parents=True, exist_ok=True)
        with (root / "stdlib/default-bindings.toml").open("w") as index:
            index.write("version=1\nstdlib_revision=1\n[default.string]\n[source.string]\n")
            for section in ("append", "template", "string_list"):
                index.write(f"[{section}]\n")
                for receiver, identity in bindings[section].items():
                    index.write(f'{receiver} = "{identity}"\n')
                    name = identity.split(".")[-1] + ".meo"
                    (units / name).write_bytes((saved / "stdlib/text/src/text" / name).read_bytes())

        try:
            embed_basic.ROOT = root
            snapshot = embed_basic.render()
            assert snapshot.count("<supportdata/shared.h>") == 1
            assert snapshot.index("<text/shared.h>") < snapshot.index("<supportdata/shared.h>")
        finally:
            embed_basic.ROOT = saved
        prefix = '#include "core/compiler_internal.h"\n' + '#include <stdio.h>\ntypedef struct {const char *a,*b;} MeoSource;\n'
        (root / "snapshot.c").write_text(prefix + snapshot +
            'int main(void) {return fputs(embedded_providers[0].includes,stdout)<0;}\n')
        exe = root / ("test.exe" if os.name == "nt" else "test")
        def compile_c(name):
            subprocess.run([cc, "-std=c99", "-I", root / "stdlib", "-I", saved / "compiler/src", root / name, "-o", exe], check=True)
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
