"""Collect actual Context entries from isolated copies of the real CLI projects."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import shutil
import tempfile

from meow.tests.integration.graphics.sdl import ROOT, LIB, deploy
from meow.tests.integration.graphics.nuklear import run, FIX, DEMO
from meow.tests.integration.graphics.workbench import environment, run as run_ui


def workflows(work, compiler, vendor):
    package = work / "nuklear"
    shutil.copytree(vendor / "nuklear", package)
    path = package / "src/nuklear/api.meo"
    src = path.read_text(encoding="utf8")
    if src != (ROOT/"meow/packages/nuklear/src/nuklear/api.meo").read_text(encoding="utf8"):
        raise ValueError("stale package")
    header, body = src.split("public class Context")
    pattern = re.compile(r"^    \w+ ([a-z]\w+)\([^)]*\) \{", re.M)
    names = set(pattern.findall(body))
    assert names == set(re.findall(r"^    \w+ ([a-z]\w+)\(",body,re.M))
    body = pattern.sub(lambda m: m[0] + ' print("visit ' + m[1] + '");', body)
    path.write_text(header.replace("import std.text;", "import std.text;\nimport std.console { print };")
                    + "public class Context" + body, encoding="utf8")
    seen = set()
    for name in ("panel","workbench"):
        run(work,compiler,"create","cli",name)
        app = work / name
        main = app / "src" / name / "main.meo"
        with (app / "meo.toml").open("a") as f:
            f.write('\n[dependencies]\nnuklear = { path = "../nuklear" }\n')
            if name == "workbench":
                for pkg in ("sdl","nuklear_sdl"):
                    shutil.copytree(vendor/pkg,work/pkg)
                    f.write(f'{pkg} = {{ path = "../{pkg}" }}\n')
        cases = [(DEMO,"panel OK"), (FIX/"interaction.meo","interaction OK"),
                 (FIX/"appearance.meo","appearance OK"), (FIX/"consumer.meo","checks OK")]
        if name == "workbench":
            shutil.copyfile(ROOT/"meow/applications/workbench/sample.txt", app/"sample.txt")
            shutil.copyfile(ROOT/"meow/applications/workbench/src/workbench/view.meo", main.with_name("view.meo"))
            cases = [(ROOT / "meow/tests/integration/graphics/workbench"/(mode+".meo"),mode+" OK") for mode in ("replay","traversal")]
            lib=work/"sdl/sdk"/LIB
            deploy(app/"build",lib)
        for source,expected in cases:
            shutil.copyfile(source,main)
            run(app,compiler,"build")
            out = (run_ui(app,compiler,"run",env=environment(lib)) if name=="workbench"
                   else run(app,compiler,"run"))
            visited = {line[6:] for line in out.splitlines() if line.startswith("visit ")}
            assert expected in out.splitlines() and visited
            seen.update(visited)
            print(source.name,len(visited),"entries",len(seen),"cumulative",flush=True)
        print("Remaining", sorted(names-seen),flush=True)
    if names != seen:
        raise RuntimeError(sorted(names-seen))
    print("PASS",len(seen),"Context methods entered via Meo project workflows")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler",type=Path,required=True)
    p.add_argument("--vendor",type=Path,required=True)
    a=p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        workflows(Path(d),a.compiler.resolve(),a.vendor.resolve())
