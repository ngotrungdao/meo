"""Bounded Phase 25A installed-package checks, no network or external regex library."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import itertools
import re
import shutil
import subprocess
import tempfile

ROOT = TESTS.parent
FIX = ROOT / "tests/stdlib/regex/regex"


def invoke(cwd, *args, status=0, error=b""):
    result = subprocess.run(args, cwd=cwd, timeout=120, capture_output=True)
    if result.returncode != status or error not in result.stderr:
        raise RuntimeError(f"{args} in {cwd} returned {result.returncode}\n"
                           f"{result.stdout[-700:]!r}\n{result.stderr[:2000]!r}")
    return result.stdout.replace(b"\r\n", b"\n")


def package_files(folder):
    sources = {}
    for path in folder.rglob("*"):
        if path.is_dir():
            continue
        name = path.relative_to(folder).as_posix()
        content = path.read_text(encoding="utf8")
        if name == "meo.toml":
            if not re.fullmatch(r'\s*\[package\]\s*name\s*=\s*"regex"\s*kind\s*=\s*"library"'
                                r'\s*stdlib_revision\s*=\s*\d+\s*', content):
                raise RuntimeError(f"unexpected regex manifest settings in {path}")
        elif (not name.startswith("src/regex/") or path.suffix != ".meo" or
              re.search(r"\b(?:unsafe|extern|NativeResource|NativePtr)\b", content)):
            raise RuntimeError(f"unexpected regex dependency at {path}")
        sources[name] = content
    if not {"meo.toml", "src/regex/api.meo"} <= sources.keys():
        raise RuntimeError(f"incomplete package {folder}")
    return sources


def registration(compiler, root):
    # Isolate the catalog toggle from both the installed and embedded sources.
    control = root / "registration"
    control.mkdir()
    exe = Path(shutil.copy2(compiler, control))
    library = control / "stdlib"
    shutil.copytree(compiler.parent / "stdlib", library)
    catalog = library / "providers.toml"
    original = catalog.read_bytes()
    trimmed = b"".join(line for line in original.splitlines(keepends=True)
                       if not line.startswith(b"regex = "))
    if trimmed == original:
        raise RuntimeError("missing regex catalog entry")
    catalog.write_bytes(trimmed)
    invoke(root, exe, "create", "cli", "untouched")
    app = root / "untouched"
    before = invoke(app, exe, "check")
    invoke(app, exe, "update")
    lock = (app / "meo.lock").read_bytes()
    invoke(root, exe, "create", "cli", "explicit")
    test = root / "explicit"
    (test / "src/explicit/main.meo").write_text(
        'module explicit; import std.regex; void main() { regex.matches("a", "a"); }\n',
        encoding="utf8")
    invoke(test, exe, "check", status=1, error=b"std.regex")
    catalog.write_bytes(original)
    invoke(test, exe, "check")
    after = invoke(app, exe, "check")
    invoke(app, exe, "update")
    if before != after or lock != (app / "meo.lock").read_bytes():
        raise RuntimeError("regex registration changed an unrelated project")
    print("PASS catalog toggle, unrelated analysis and byte-identical lock", flush=True)


def boundary(compiler, root):
    if package_files(ROOT / "stdlib/regex") != package_files(compiler.parent / "stdlib/regex"):
        raise RuntimeError("installed std.regex differs from source")
    for name, body in (
        ("plain", 'import std.console { print };\nvoid main() { print("hello"); }'),
        ("search", 'import std.regex;\nvoid main() { regex.matches("a", "a"); }')
    ):
        src = root / (name + ".meo")
        out = root / (name + ".c")
        src.write_text(body, encoding="utf8")
        invoke(root, compiler, "--emit-c", src, out)
        emitted = out.read_bytes()
        if re.search(rb"(?i)\b(?:pcre2?_\w+|regcomp|regexec|regfree|re2::\w+|meoRegex\w*)\b", emitted):
            raise RuntimeError(f"external regex calls in {out}")
        if name == "plain" and re.search(rb"std\.regex\b|unsupported backreference", emitted):
            raise RuntimeError("unrelated program acquired regex")
    print("PASS std.regex source, installation and emitted-C boundary", flush=True)


def span(match, group=0):
    if match is None or match.start(group) < 0:
        return "-"
    return f"{match.start(group)},{match.end(group)}"


def oracle():
    # Only common semantics. Python permits a nonempty match immediately after
    # an empty one at the same offset, so test those cases separately in Meo.
    patterns = (
        "", "a", "a|aa", "aa|a", "a|", "a*", "a+", "a??b", "a+?", "a{0}",
        "a{1,}", "a{0,2}", "(?:ab){1,2}?", "a{1,2}?", "^a+$", "a*b|ba",
        "[a-z0-9]+", "[^ab]", r"\w+", r"\D+", r"\.", ".", "(a)?(b)",
        "(a|aa)b", "(a+?)(a*)", "(a*)(a*)", "((ab)|a)+", "(a|b){2,3}",
        "(?:a?)*", "([a-b]+)c|ab", "(?:ab|a)+?b", "é(🙂)?",
    )
    subjects = ["".join(chars) for n in range(4) for chars in itertools.product("ab", repeat=n)]
    subjects += ["abc", "babca", "🙂é🙂", ".5", "hello123!"]
    rows, answers = [], []
    for pattern in patterns:
        compiled = re.compile(pattern, re.ASCII)
        for subject in subjects:
            rows.append(f"{pattern}\t{compiled.groups}\t{subject}")
            line = f"{str(bool(compiled.fullmatch(subject))).lower()} {span(compiled.search(subject))}"
            for match in compiled.finditer(subject):
                line += " |" + " ".join(span(match, i) for i in range(compiled.groups + 1))
            answers.append(line)
    return rows, answers


def vectors(compiler, root):
    rows, answers = oracle()
    invoke(root, compiler, "create", "cli", "vectors")
    project = root / "vectors"
    (project / "src/vectors/main.meo").write_bytes((FIX / "vectors.meo").read_bytes())
    (project / "rows.txt").write_bytes("\n".join(rows).encode())
    invoke(project, compiler, "build")
    release = invoke(project, compiler, "run")
    invoke(project, compiler, "build", "--debug")
    debug = invoke(project, project / "build/debug" / ("vectors" + compiler.suffix))
    for mode, output in (("release", release), ("debug", debug)):
        lines = output.decode("utf8").splitlines()
        if len(lines) != len(rows):
            raise RuntimeError(f"{mode} produced {len(lines)} lines, expected {len(rows)}")
        for row, got, want in zip(rows, lines, answers):
            if got != want:
                raise RuntimeError(f"{mode} {row!r} got {got!r} expected {want!r}")
    print(f"PASS debug and release, {len(rows)} differential cases, ownership and limits", flush=True)


def search(compiler, root):
    invoke(root, compiler, "create", "cli", "regex_search")
    app = root / "regex_search"
    source = Path("src/regex_search/main.meo")
    (app / source).write_bytes((ROOT / "examples/regex_search" / source).read_bytes())
    filename = "Tiếng Việt 42.txt"
    (app / filename).write_bytes("🙂 tea42 tea7".encode())
    (app / "many.txt").write_bytes(b"a" * 65)
    invoke(app, compiler, "build")
    exe = app / "build" / ("regex_search" + compiler.suffix)
    invoke(app, compiler, "build", "--debug")
    debug = app / "build/debug" / exe.name
    for command in ((compiler, "run", "--"), (debug,)):
        output = invoke(app, *command, "regex", "tea[0-9]+", filename)
        if output != b"2 7\n8 12\n":
            raise RuntimeError(f"regex file search returned {output!r}")
    for binary in (exe, debug):
        if invoke(app, binary, "literal", "tea", filename) != b"2 5\n8 11\n":
            raise RuntimeError("literal file search")
        if invoke(app, binary, "literal", "tea[0-9]+", filename):
            raise RuntimeError("literal interpreted as pattern")
        invoke(app, binary, "regex", "é(", filename, status=2, error=b"pattern error at scalar 1")
        invoke(app, binary, "regex", "a", "missing.txt", status=2, error=b"file error")
        invoke(app, binary, "bad", "tea", filename, status=2, error=b"usage")
        for mode in ("literal", "regex"):
            if invoke(app, binary, mode, "a", "many.txt", status=2, error=b"search limit"):
                raise RuntimeError("partial result published on limit")
    before = exe.read_bytes()
    (app / source).write_text("module regex_search;\nvoid main() { unknownName(); }\n", encoding="utf8")
    invoke(app, compiler, "build", status=1, error=b"unknownName")
    if exe.read_bytes() != before or invoke(app, exe, "regex", "tea", filename) != b"2 5\n8 11\n":
        raise RuntimeError("failed build damaged published executable")
    print("PASS file search, Unicode paths, rejection, bounded results and atomic output", flush=True)


def tutorial(compiler, root):
    guide = (ROOT / "docs/stdlib/regex.md").read_text(encoding="utf8")
    source = guide.split("```meo\n", 1)[1].split("```", 1)[0]
    invoke(root, compiler, "create", "cli", "tags")
    app = root / "tags"
    (app / "src/tags/main.meo").write_bytes(source.encode())
    invoke(app, compiler, "build")
    if invoke(app, compiler, "run") != "true\n2\nCafé\n42/Café\n".encode():
        raise RuntimeError("regex guide example")
    print("PASS std.regex guide example", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    compiler = parser.parse_args().compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="meo regex ") as temp:
        root = Path(temp).resolve()
        registration(compiler, root)
        boundary(compiler, root)
        vectors(compiler, root)
        search(compiler, root)
        tutorial(compiler, root)


if __name__ == "__main__":
    main()
