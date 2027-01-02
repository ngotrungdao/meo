"""Deep-copy reviewed string records. Never expose the managed layout to C."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
from copy import deepcopy
import json
import shutil
import tempfile
from types import SimpleNamespace

from tests.interop.replies.native_advanced_reply_tests import contracts, rejected
from tests.interop.bindings.native_author_tests import require
from native_bindings import render
from tests.interop.providers.native_call_plan_tests import compile_probe, sweep_program
from tests.interop.bindings.native_generation_tests import Project, published, put, run, tree

HERE = TESTS / "interop/replies/reply18_text"


def verify(compiler, root, sanitize):
    source = (HERE / "main.meo").read_text()
    run(compiler, "create", "cli", "captions", cwd=root)
    app = root / "captions"
    path = app / "src/captions/main.meo"
    with (app / "meo.toml").open("a") as f:
        f.write('\n[native]\nsource="bridge.h"\nheaders=["provider.h"]\nunits=["provider.c"]\n')
    put(app / "bridge.h", "/* separate unit */\n")
    for name in ("provider.c", "provider.h"):
        shutil.copyfile(HERE / name, app / name)
    put(path, source)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "copy or validation")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("captions" + compiler.suffix), cwd=app) == "42", "debug")
    print("PASS separate C provider, release and debug", flush=True)
    for declaration, diagnostic in (
        ('record Unused { string textValue2; }',
         "record 'Unused' must be used by a channel, C export or c_reply text row"),
        ('record Generic<T : value> { T itemValue; }', "records cannot be generic"),
        ("class Holder { Label savedValue; }", "record 'Label' cannot be stored in a class field"),
        ("class Holder { static Label? savedValue; }", "record 'Label' cannot be stored in a class field"),
        ("class Holder { embed Map<int64, embed List<Label>> savedChild; }",
         "record 'Label' cannot be stored in a class field"),
        ("T identity<T : value>(T argValue) { return argValue; } "
         "Label apply(Label argValue) { return identity<Label>(argValue); }",
         "record 'Label' cannot be used as a generic type argument"),
        ("class Owner {} record Broken { weak Owner ownerView; } "
         "void test() { own Channel<Broken> rowsOwner = new Channel<Broken>(1, 64); }",
         "no weak references"),
    ):
        rejected(compiler, app, path, source + "\n" + declaration + "\n", diagnostic)
    for bad in ("string? detail", "int64 detail"):
        rejected(compiler, app, path, source.replace("string detail", bad), "non-null string field")
    rejected(compiler, app, path, source.replace("copy List<Label>", "Label"), "pointer-free extern C")
    put(path, source)
    put(root / "raw.meo", source.split("\n", 1)[1])
    run(compiler, "--emit-c", "--c-header", HERE / "provider.h", root / "raw.meo", root / "program.c", cwd=root)
    probe = SimpleNamespace(compiler=compiler, root=root)
    exe, env = compile_probe(probe, "reference", HERE / "reference.c", HERE, sanitize)
    require(run(exe, cwd=root, env=env) == "42", "C control")
    counts = sweep_program(probe, HERE, sanitize, HERE, "42", "-finstrument-functions")
    require(counts["copied"] == 4 and counts["retired"] == 1 and counts["row_drops"] >= 2 and
            counts["field_drops"] == counts["row_drops"] * 2 and counts["owners"] == 8, counts)
    require(run(compiler, "run", cwd=app) == "42", "recovery")
    print("PASS source retirement, partial field cleanup and recovery", counts, flush=True)

    code = source[source.index("int64 readLabels"):source.index("void main()")]
    author = Project(compiler, root / "author", "captions", "provider.h", "provider.c",
                     "module captions;\n" + code.replace("int64 verify()", "public int64 verify()"))
    for name in ("provider.c", "provider.h"):
        shutil.copyfile(HERE / name, author.pkg / name)
    manifest = author.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('headers=["bindings.h"]', 'headers=["provider.h","bindings.h"]'))
    put(author.pkg / "VERSION", "1\n")
    spec = contracts()["lines"]["reply"]
    spec.update(inputs=["copy List<Label>"], limits=dict(bytes=168, entries=4),
                text_records=dict(Label=["title", "detail"]))
    spec["text"]["limit"] = 168
    spec["snapshots"]["limit"] = 4
    functions = dict(labels=dict(reply=spec))
    report = author.inspect(functions)
    author.review(functions)
    image, rows = author.generate()
    files, expected = render("captions", "provider.h", report, json.loads(author.approved.read_bytes())["contracts"])
    require(rows == expected and all((image / name).read_bytes() == data for name, data in files.items()), rows)
    bindings = (image / "src/captions/bindings.meo").read_text(encoding="utf-8")
    require(bindings.count('record Label {') == 1, "missing or repeated C reply layout")
    client, lines = author.consumer(image)
    require(lines == ["42"], lines)
    before = tree(author.out), author.approved.read_bytes(), published(client)
    for layout in ({"Label": []}, {"Label": ["x", "x"]}, {"Label": ["_private"]}, {"Missing": ["x"]}):
        bad = deepcopy(functions)
        bad["labels"]["reply"]["text_records"] = layout
        author.review(bad, error="text record")
        require(before == (tree(author.out), author.approved.read_bytes(), published(client)), "review rollback")
    print("PASS reviewed field order, independent consumer, invalid review rollback")
    return counts


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="text records ") as folder:
        counts = verify(args.compiler.resolve(strict=True), Path(folder).resolve(), args.sanitize)
        if args.report:
            put(args.report, json.dumps(counts, indent=2, sort_keys=True) + "\n")
