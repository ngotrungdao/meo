"""Exercise invalidation by later arguments, late record failure and recovery."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import shutil
import subprocess
import tempfile
from types import SimpleNamespace

from tests.interop.bindings.native_author_tests import require
from tests.interop.providers.native_call_plan_tests import sweep_program
from tests.interop.bindings.native_generation_tests import put, run
from tests.interop.providers.native_types_tests import invoke

HERE = TESTS / "interop/replies/reply18_lifetime"


def verify(compiler, root, baseline, sanitize):
    run(compiler, "create", "cli", "lifetime", cwd=root)
    app = root / "lifetime"
    path = app / "src/lifetime/main.meo"
    source = (HERE / "main.meo").read_text()
    if baseline:
        for statement in ("itemView?.numberValue", "itemView?.read()", "itemView?.increment(nValue)"):
            body = source[source.index("class Item"):source.index("class Parent")]
            code = source.splitlines()[7] + "\n" + body
            code += "int64 handler(weak Item itemView, int64 nValue) { return " + statement + " ?? -1; }\n"
            code += "void main() { own Item itemOwner = new Item(); unsafe { change(itemOwner, 0, handler); } }\n"
            put(path, "module lifetime;\n" + code)
            p = invoke(compiler, app, "check")
            if statement.endswith(")"):
                require(p.returncode and "c_reply" in p.stderr, p)
            else:
                require(p.returncode == 0, p)
            print("BASELINE", statement, p.stderr.strip() or "accepted")
        return
    with (app / "meo.toml").open("a") as f:
        f.write('\n[native]\nsource="bridge.h"\nheaders=["provider.h"]\nunits=["provider.c"]\n')
    put(app / "bridge.h", "/* separate unit */\n")
    for name in ("provider.c", "provider.h"):
        shutil.copyfile(HERE / name, app / name)
    put(path, source)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "weak revalidation")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("lifetime"+compiler.suffix), cwd=app) == "42", "debug revalidation")
    put(root / "raw.meo", source.split("\n", 1)[1])
    run(compiler, "--emit-c", "--c-header", HERE / "provider.h", root / "raw.meo", root / "program.c", cwd=root)
    counts = sweep_program(SimpleNamespace(root=root, compiler=compiler), HERE, sanitize, HERE, "42")
    for mode, text in (("unicode", "invalid Unicode scalar"), ("overflow", "integer arithmetic error")):
        p = subprocess.run([root / ("account"+compiler.suffix), mode], cwd=root, timeout=25,
                           text=True, capture_output=True)
        require(p.returncode == 1 and text in p.stderr and "pending 0" in p.stderr and "final 0" in p.stderr
                and "Sanitizer" not in p.stderr, p)
    require(run(compiler, "run", cwd=app) == "42", "recovery")
    print("PASS expired receiver, aliases, invalid last field, overflow, recovery", counts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="reply lifetime ") as folder:
        verify(args.compiler.resolve(strict=True), Path(folder).resolve(), args.baseline, args.sanitize)
