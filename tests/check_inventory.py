"""Check command metadata and trace test assets without importing any suite."""
import argparse
import ast
from collections import defaultdict
import json
from pathlib import Path, PureWindowsPath
import re
from string import Formatter
import sys
import os
import posixpath

ROOT = Path(__file__).resolve().parents[1]
TIERS = set("quick standard engine editor hardware desktop candidate matrix fault scale platform manual".split())
FIELDS = set("root compiler python cc install dist scratch stdlib code vsix lldb".split())
TARGETS = {"host", "Windows", "Linux", "macOS", "macOS arm64", "Android x86_64",
           "Android arm64", "installed distribution", "installed stdlib"}
TOPICS = set("language ownership nullable classes records generics collections expressions memory "
             "concurrency interop stdlib compiler runtime tooling platform integration documentation".split())


def validate(entries, root):
    ids = set()
    for entry in entries:
        key = entry["id"]
        if not key or key.casefold() in ids:
            raise ValueError(f"duplicate or empty ID {key}")
        ids.add(key.casefold())
        for name in ("targets", "rules", "cost", "subsystem", "expected", "topics", "command"):
            if not entry.get(name):
                raise ValueError(f"{key}: missing {name}")
        if entry["tier"] not in TIERS or set(entry["targets"]) - TARGETS or set(entry["topics"]) - TOPICS:
            raise ValueError(f"{key}: unknown tier, host or topic")
        gate = entry.get("gate")
        if gate and (entry["tier"] != "manual" or gate not in ("stress", "live-tcp", "historical", "review")):
            raise ValueError(f"{key}: invalid execution gate")
        cmd = entry["command"]
        if "--loopback" in cmd and gate != "live-tcp":
            raise ValueError(f"{key}: ungated loopback")
        if "--stress" in cmd and gate != "stress":
            raise ValueError(f"{key}: ungated stress")
        if key == "native-practical-baseline" and gate != "historical":
            raise ValueError(f"{key}: historical compiler required")
        for arg in cmd:
            for _, token, _, _ in Formatter().parse(arg):
                if token is not None and token not in FIELDS:
                    raise ValueError(f"{key}: unknown placeholder {token}")
            if arg.endswith(".py") and not (root / arg).is_file():
                raise ValueError(f"{key}: missing script {arg}")


def unique_keys(pairs):
    values = {}
    for key, value in pairs:
        if key in values:
            raise ValueError(f"duplicate manifest key {key}")
        values[key] = value
    return values


def manifest_inputs(tests):
    runtime = json.loads((tests / "runtime/cases/runtime_cases.json").read_text(encoding="utf8"), object_pairs_hook=unique_keys)
    names = set()
    for row in runtime:
        name = row["Name"]
        if name.casefold() in names:
            raise ValueError(f"duplicate runtime ID {name}")
        names.add(name.casefold())
        key = row.get("FixtureRoot")
        base = {"weak_returns": tests / "runtime/weak_returns",
                "weak_lifetime": tests / "runtime/weak_lifetime",
                "examples": tests.parent / "examples", None: tests}[key]
        if not row.get("Sources"):
            raise ValueError(f"missing fixture list for {name}")
        for source in row["Sources"]:
            if "\\" in source or PureWindowsPath(source).anchor or ".." in Path(source).parts:
                raise ValueError(f"{name}: expected a portable source path, got {source}")
            yield base / source, "runtime_cases.json/" + name
    data = json.loads((tests / "language/diagnostics/rejection_cases.json").read_text(encoding="utf8"), object_pairs_hook=unique_keys)
    if not names or not data["rejections"] or not data["modules"]:
        raise ValueError("empty case selection")
    if set(data["sources"]) != set(data["rejections"]):
        raise ValueError("rejection IDs differ from registered source IDs")
    ids = [*data["modules"], *data["rejections"], "multi-file"]
    if len(set(name.casefold() for name in ids)) != len(ids):
        raise ValueError("duplicate rejection ID")
    for name in data["rejections"]:
        yield tests / data["sources"][name], "rejection_cases.json/" + name
    for name in data["modules"]:
        yield tests / "language/modules/projects" / name / "main.meo", "rejection_cases.json/" + name


def imported_inputs(root, text, label, by_name):
    for node in ast.walk(ast.parse(text, filename=label)):
        modules = []
        if isinstance(node, ast.ImportFrom) and node.module:
            modules.append(node.module)
            if node.module == "tests" or node.module.startswith("tests."):
                modules.extend(node.module + "." + a.name for a in node.names)
        elif isinstance(node, ast.Import):
            modules.extend(alias.name for alias in node.names)
        for module in modules:
            candidates = by_name.get(module.split(".")[-1] + ".py", ())
            if module.startswith("tests."):
                expected = module.replace(".", "/") + ".py"
                for path in candidates:
                    if path.relative_to(root).as_posix() == expected:
                        yield path
            elif len(candidates) == 1:
                yield candidates[0]


def test_roots(root):
    return (root/"tests",root/"meow/tests",root/"tools/packages/tests")

def trace(root, entries):
    tests = root / "tests"
    owners = defaultdict(set)
    assets = {p for base in test_roots(root) for p in base.rglob("*") if p.is_file()
              and "__pycache__" not in p.parts and p.suffix != ".pyc"}
    owners[tests / "__init__.py"].add("test package")
    for base in test_roots(root):
        if base != tests and (base/"run.py").is_file(): owners[base/"run.py"].add("product inventory entry")
    prefixes=tuple(base.relative_to(root).as_posix()+"/" for base in test_roots(root))
    for e in entries:
        for arg in e["command"]:
            if arg.startswith(prefixes) and arg.endswith(".py"):
                owners[root / arg].add("id:" + e["id"])
    exact = {p.as_posix() for p in assets}
    for path, source in manifest_inputs(tests):
        if not path.is_file() or (tests in path.parents and path.as_posix() not in exact):
            raise ValueError(f"{source}: missing fixture {path}")
        owners[path].add(source)
    groups = json.loads((tests / "compiler/probes/cleanup_groups.json").read_text(encoding="utf8"))
    for index, group in enumerate(groups):
        if len(group) < 2:
            raise ValueError(f"cleanup group {index} requires a valid and a rejected input")
        for name in group:
            if (tests / name).as_posix() not in exact:
                raise ValueError(f"cleanup group {index}: missing input {name}")
            owners[tests / name].add(f"compiler/probes/cleanup_groups.json/{index}")
    for path in (tests / "language/nullable/promotion.json",
                 tests / "language/generics/collection_arguments.json"):
        if not path.is_file() or not path.with_suffix(".py").is_file():
            raise ValueError(f"missing case data or suite {path}")
        owners[path].add(path.with_suffix(".py").relative_to(root).as_posix())
    sources = [p for p in assets if p.suffix in (".py", ".sh", ".ps1", ".js", ".c", ".h")]
    # Documents explain a case but cannot keep an orphaned input registered.
    for base in test_roots(root):
        catalog = base / "staged_inputs.json"
        if not catalog.is_file():
            if base == tests:
                raise ValueError("missing staged-input registry")
            continue
        owners[catalog].add("tests/check_inventory.py")
        staged = json.loads(catalog.read_text(encoding="utf8"))
        for consumer, paths in staged.items():
            source = (base / consumer).resolve()
            if source.as_posix() not in exact:
                raise ValueError(f"missing staged consumer {consumer}")
            for path in paths:
                target = (base / path).resolve()
                if target.as_posix() not in exact:
                    raise ValueError(f"{consumer}: missing staged input {path}")
                owners[target].add(source.relative_to(root).as_posix())

    for folder, pattern in ((".github/workflows", "*.yml"), ("scripts", "*.py"), ("meow/scripts", "*.py")):
        sources.extend((root / folder).rglob(pattern))
    # Preserve ambiguous or dynamically built paths for review. A name hit
    # alone is only a candidate consumer, never evidence for deletion.
    by_name = defaultdict(list)
    for path in assets:
        by_name[path.name].append(path)
    for source in sorted(sources):
        text = source.read_text(encoding="utf-8-sig")
        label = source.relative_to(root).as_posix()
        if source.suffix == ".py":
            for stem in re.findall(r"""["'](\w+)["']""", text):
                for path in by_name.get(stem + ".c", ()):
                    if "probe" in stem:
                        owners[path].add(label)
        for name in set(re.findall(r"[\w.-]+\.[A-Za-z0-9_]+", text)):
            for path in by_name.get(name, ()):
                if path != source and (len(by_name[name]) == 1 or path.relative_to(root).as_posix() in text):
                    owners[path].add(label)
        if source.suffix == ".py":
            for path in imported_inputs(root, text, label, by_name):
                if path != source:
                    owners[path].add(label)
    return {os.path.relpath(p, tests).replace("\\", "/"): sorted(owners[p]) for p in sorted(assets)}


def reconcile(routes, review):
    for name in sorted(set(review) - set(routes)):
        raise ValueError(f"stale review entry {name}")
    for name, refs in routes.items():
        if name in review:
            if refs:
                raise ValueError(f"review can now be retired for {name}")
            if not review[name].strip():
                raise ValueError(f"empty review for {name}")
            for consumer in re.findall(r"tests/([\w/-]+\.py)", review[name]):
                if consumer not in routes:
                    raise ValueError(f"{name}: missing reviewed consumer {consumer}")
        elif not refs:
            raise ValueError(f"unclassified test asset {name}")


def verify_routes(root):
    """Check paths using the on-disk spelling even on case-insensitive hosts."""
    tests = root / "tests"
    paths = {p.relative_to(root).as_posix() for base in test_roots(root) for p in base.rglob("*")}
    for name in sorted(paths):
        path = root / name
        if path.suffix not in {".c", ".cpp", ".h", ".m"}:
            continue
        for include in re.findall(r'^\s*#\s*include\s+"(\.\./[^"]+)"',
                                  path.read_text(encoding="utf8"), re.MULTILINE):
            target = (path.parent / include).resolve()
            if not target.is_file():
                raise ValueError(f"{name}: missing relative include {include}")
    inputs = json.loads((tests / "support/inputs.json").read_text(encoding="utf8"))
    for key, path in inputs.items():
        if Path(path).name != key or posixpath.normpath("tests/" + path) not in paths:
            raise ValueError(f"missing or misnamed input {key} at {path}")
    for workflow in (root / ".github/workflows").glob("*.yml"):
        for path in re.findall(r"\btests/[\w./-]+\.(?:py|meo|cpp|c|h|sh|ps1)\b", workflow.read_text(encoding="utf8")):
            if path not in paths:
                raise ValueError(f"{workflow}: stale workflow path {path}")


def verify_wrappers(tests):
    """Keep retired test roots and legacy entry points out of active suites."""
    for folder in ("harness", "fixtures"):
        if (tests / folder).exists():
            raise ValueError(f"retired test directory {folder}")
    for path in tests.rglob("*.py"):
        if re.match(r"phase\d", path.name):
            raise ValueError(f"phase-named implementation {path}")
        source = path.read_text(encoding="utf8")
        if source.startswith('"""Legacy entry point.'):
            raise ValueError(f"broken legacy wrapper or obsolete redirect {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    tests = ROOT / "tests"
    from support.catalogue import load_catalogue
    entries = load_catalogue(tests / "test_inventory.json", ROOT)
    validate(entries, ROOT)
    verify_wrappers(tests)
    verify_routes(ROOT)
    routes = trace(ROOT, entries)
    review = json.loads((tests / "asset_review.json").read_text(encoding="utf8"))
    review.update({"../meow/tests/" + key: value for key, value in json.loads((ROOT / "meow/tests/asset_review.json").read_text(encoding="utf8")).items()})
    if args.report:
        args.report.write_text(json.dumps(dict(commands=entries, consumers=routes, review=review),
                                          indent=2) + "\n", encoding="utf8")
    reconcile(routes, review)
    print(f"PASS inventory: {len(entries)} commands, {len(routes)} assets, {len(review)} reviewed paths")


if __name__ == "__main__":
    main()
