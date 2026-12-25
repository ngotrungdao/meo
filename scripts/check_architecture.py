"""Audit MEO source dependencies without compiling or modifying the tree."""
import argparse
import ast
from collections import defaultdict
import hashlib
from pathlib import PurePosixPath, Path
import posixpath
import re

from compiler_sources import ROOT, GROUPS, sources
from embed_basic import HEADER, render, tomllib

POLICY = ROOT / "scripts/architecture.edges"
SNAPSHOT = "compiler/src/embedded_basic.h"
TABLES = {"stdlib/text/native/unicode/" + n + ".h" for n in
          ("unicode_case_data", "combining", "word_data", "normalization_data")}
GENERATORS = {"scripts/generate_unicode_case.py", "scripts/generate_unicode_extensions.py"}
LAUNCH = {"system", "popen", "_popen", "execve", "execvp", "posix_spawn", "posix_spawnp",
          "CreateProcessA", "CreateProcessW", "CreateProcess", "ShellExecuteW"}
# The shared model is declarative. Its function declarations are not permission
# to call any implementation that happens to be visible there.
ALLOWED = {
    "api": set(),
    "model": {"api"},
    "core": {"api", "model", "frontend", "sema"},
    "frontend": {"api", "model"},
    "sema": {"api", "model"},
    "backend": {"api", "model", "sema", "runtime"},
    "runtime": set(),
    "driver": {"api"},
    "snapshot": set(),
}
TOKEN = re.compile(r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'""", re.S)
INCLUDE = re.compile(r'(?m)^[ \t]*#[ \t]*include\s*([<"])([^>"\n]+)[>"]')
FUNCTION = re.compile(r"(?m)^(?!typedef\b)([A-Za-z_][\w *]+?)\b(\w+)\s*\([^;{}]*\)\s*\{")
USE = re.compile(r"(?<![\w.>])\b(\w+)\b(\s*\()?")
EXTERN = re.compile(r"(?m)^extern\s+(?!const\b)[^;()]*?\b(\w+)\s*;")
BRACE = re.compile("[{}]")


def owner(path):
    parts = PurePosixPath(path).parts
    if parts[0] == "stdlib":
        return "std." + parts[1]
    if parts[0] == "driver":
        return "driver"
    if parts[0] == "runtime":
        return "runtime"
    if path == SNAPSHOT:
        return "snapshot"
    if parts[1] == "include":
        return "api"
    if parts[1] == "runtime":
        return "runtime"
    if parts[1] == "src":
        if parts[2] == "core":
            if len(parts) == 4 and parts[3] in {"compiler.c", "compiler_modules.c", "analysis.c"}:
                return "core"
            return "model"
        if parts[2] == "source":
            return "frontend"
        if parts[2] in ("symbols", "types", "ownership", "effects"):
            return "model" if path.endswith(".h") else "sema"
        if parts[2] == "lowering":
            return "backend"
        if parts[2] == "debug":
            return "backend"
        if len(parts) == 3 and parts[2] == "standard_packages.h":
            return "model" if path.endswith(".h") else "core"
        if parts[2] in ("frontend", "sema", "driver"):
            return parts[2]
        if parts[2:4] == ("codegen", "c"):
            return "backend"
    raise ValueError("unclassified source: " + path)


def inputs():
    paths = {}
    for tree in ("compiler", "stdlib", "driver", "runtime"):
        for p in sorted((ROOT / tree).rglob("*")):
            if p.suffix in (".c", ".h"):
                path = p.relative_to(ROOT).as_posix()
                if path in TABLES or path == SNAPSHOT:
                    paths[path] = ""
                else:
                    paths[path] = p.read_text(encoding="utf8")
    return paths


def package_edges():
    library = ROOT / "stdlib"
    for p in sorted(library.rglob("*.meo")):
        path = p.relative_to(ROOT).as_posix()
        text = TOKEN.sub(" ", p.read_text(encoding="utf8"))
        for name in re.findall(r"\bimport\s+std\.(\w+)", text):
            yield f"import {path} std.{name}"
    for p in sorted(library.glob("*/meo.toml")):
        native = tomllib.loads(p.read_text(encoding="utf8")).get("native", {})
        names = [native["source"]] if "source" in native else native.get("sources", [])
        for i, name in enumerate(names):
            yield f"native {p.relative_to(ROOT).as_posix()} {i} {name}"


def definitions(code):
    # Match project-style definitions at column zero. Only inspect their bodies,
    # never prototypes, strings or declarations from the shared headers.
    for match in FUNCTION.finditer(code):
        depth = 1
        for brace in BRACE.finditer(code, match.end()):
            depth += 1 if brace[0] == "{" else -1
            if depth == 0:
                yield match[2], "static" in match[1].split(), code[match.end():brace.start()]
                break


def inspect(files):
    graph, debt = set(), set()
    headers, functions = defaultdict(list), defaultdict(set)
    bodies, shared = {}, set()
    for path, raw in files.items():
        owner(path)
        headers[posixpath.basename(path)].append(path)
        raw = raw.replace("\\\n", "")
        if owner(path) == "runtime":
            # Runtime fragments are C literals in headers, then C in the emitted unit.
            raw += "\n" + "".join(ast.literal_eval(m[1]) for m in re.finditer(
                r'(?m)^[ \t]*("(?:\\.|[^"\\])*")[ \t]*;?[ \t]*$', raw))
        # Keep header names through comment removal, then mask all literals.
        text = TOKEN.sub(lambda m: " " if m[0].startswith("/") else m[0], raw)
        code = TOKEN.sub(" ", text)
        defs = list(definitions(code))
        bodies[path] = text, defs
        if path.endswith(".h"):
            shared.update(EXTERN.findall(code))
        for name, private, _ in defs:
            if not private or (owner(path) == "runtime" and name.startswith("meo_")):
                functions[name].add(path)

    def edge(path, kind, target, detail=""):
        src, dst = owner(path), owner(target)
        item = " ".join((kind, path, target, detail)).rstrip()
        graph.add(item)
        if src == dst:
            return
        if dst in ALLOWED.get(src, set()):
            return
        if kind == "call" and src in {"frontend", "sema", "backend", "model"}:
            if target == "compiler/src/core/compiler.c" and detail.split("->")[1] in {
                    "allocate", "fail", "locate", "equal"}:
                return
        debt.add(item)

    for path, (text, defs) in bodies.items():
        for match in INCLUDE.finditer(text):
            name = match[2].replace("\\", "/")
            candidates = (posixpath.dirname(path), "compiler/src", "compiler/include",
                          "driver", "runtime", "")
            target = next((p for p in (posixpath.normpath(posixpath.join(d, name))
                                        for d in candidates) if p in files), None)
            if not target and len(headers[name]) == 1:
                target = headers[name][0]
            if target:
                edge(path, "include", target)
            elif match[1] == '"' and name != "tomlc17.h":
                raise ValueError(f"{path}: unresolved include {name}")
        local = {n for n, _, _ in defs}
        for caller, _, body in defs:
            for match in USE.finditer(body):
                name = match[1]
                if match[2] and name not in local:
                    for target in functions.get(name, ()):
                        edge(path, "call", target, caller + "->" + name)
                    if name in LAUNCH and owner(path) not in {"driver", "std.process"}:
                        item = f"launch {path} {caller}->{name}"
                        graph.add(item)
                        debt.add(item)
                if name in shared and name != "environ":
                    item = f"state {path} {caller}->{name}"
                    if name == "meo_context":
                        field = re.match(r"\s*->\s*(\w+)", body[match.end(1):])
                        if field:
                            item = f"context {path} {caller}->{field[1]}"
                    graph.add(item)
                    debt.add(item)
    return graph, debt


def check_inputs(files):
    listed = {p.relative_to(ROOT).as_posix() for g in GROUPS for p in sources(g)}
    actual = {p for p in files if p.endswith(".c") and owner(p) in
              ("frontend", "sema", "backend", "core")} - {"compiler/src/core/compiler.c"}
    if listed != actual:
        raise ValueError("compiler_sources.py mismatch: " + str(sorted(listed ^ actual)))
    if HEADER.read_text(encoding="utf8") != render():
        raise ValueError("stale embedded_basic.h: run python scripts/embed_basic.py")


def generated():
    for path in sorted(TABLES | GENERATORS):
        digest = hashlib.sha256((ROOT / path).read_text(encoding="utf8").encode()).hexdigest()
        yield f"generated {path} {digest}"


def cycles(graph, kinds):
    # Project all platform branches onto file names. A file cycle need not
    # correspond to recursive functions or even to a single executable.
    reachable = defaultdict(set)
    for item in graph:
        kind, source, target, *_ = item.split()
        if kind in kinds:
            reachable[source].add(target)
    nodes = sorted(reachable)
    for via in nodes:
        for source in nodes:
            if via in reachable[source]:
                reachable[source].update(reachable[via])
    for source in nodes:
        group = sorted(t for t in reachable[source] if source in reachable.get(t, ()))
        if len(group) > 1 and source == group[0]:
            yield group


def report(files, graph, stream):
    for path in sorted(files):
        print("owner", owner(path), path, file=stream)
    for item in sorted(graph):
        print(item, file=stream)
    for kinds in (("include",), ("call",), ("include", "call")):
        for group in cycles(graph, kinds):
            print("cycle", "+".join(kinds), len(group), *group, file=stream)


def violations(observed, approved):
    return [("unapproved" if item in observed else "obsolete") + " " + item
            for item in sorted(observed ^ approved)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report", type=Path, help="write observed graph outside the policy file")
    args = parser.parse_args()
    files = inputs()
    check_inputs(files)
    graph, debt = inspect(files)
    artifacts = set(generated()) | set(package_edges())
    debt.update(artifacts)
    graph.update(artifacts)
    if args.report:
        with args.report.open("x", encoding="utf8", newline="\n") as f:
            report(files, graph, f)
    approved = {s for s in POLICY.read_text(encoding="utf8").splitlines() if s and not s.startswith("#")}
    errors = violations(debt, approved)
    if errors:
        print(*errors, sep="\n")
        raise SystemExit(1)
    print(f"PASS {len(files)} inputs, {len(graph)} dependencies, {len(debt)} policy entries")


if __name__ == "__main__":
    main()
