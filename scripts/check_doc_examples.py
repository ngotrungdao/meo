"""Run marked Meo examples as isolated CLI projects, one build at a time."""
import argparse
from collections import Counter
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BLOCK = re.compile(r"^```meo[ \t]*\n(.*?)^```[ \t]*$", re.M | re.S)


def parse(code):
    project = "sample"
    if code.startswith("// project: "):
        header, _, code = code.partition("\n")
        project = header.removeprefix("// project: ").strip()
        if not re.fullmatch(r"[a-z][a-z0-9_]*", project):
            raise ValueError("invalid example project name")
    header, _, body = code.partition("\n")
    match = re.fullmatch(r"// (stdout|error|fixture|requires): *(.*)", header)
    if not match:
        if re.match(r"// (?:project|stdout|error|fixture|requires)\b", header):
            raise ValueError("malformed example marker")
        if project != "sample" or re.search(r"^void main\(", code, re.M):
            raise ValueError("mark a complete program with stdout, error, fixture or requires")
        return "excerpt", project, "", code
    kind, expected = match.groups()
    if kind != "stdout" and not expected.strip():
        raise ValueError("missing diagnostic, fixture path or prerequisite")
    return kind, project, expected.replace("\\n", "\n"), body


def invoke(cwd, compiler, *args, status=0, stdin=""):
    result = subprocess.run([compiler, *args], cwd=cwd, capture_output=True, input=stdin,
                            timeout=90, encoding="utf-8", errors="replace")
    if result.returncode != status or re.search(
            r"ALARM|accounting mismatch|live allocation at exit|Sanitizer", result.stderr):
        raise RuntimeError(result)
    return result


def exercise(compiler, kind, project, expected, body):
    with tempfile.TemporaryDirectory(prefix="meo-docs-") as folder:
        root = Path(folder)
        invoke(root, compiler, "create", "cli", project)
        app = root / project
        source = app / f"src/{project}/main.meo"
        stdin = ""
        if body.startswith("// stdin: "):
            header, _, body = body.partition("\n")
            stdin = header.removeprefix("// stdin: ").replace("\\n", "\n")
        if body.startswith("// file: "):
            header, _, body = body.partition("\n")
            name, separator, contents = header.removeprefix("// file: ").partition(" ")
            if not separator or not re.fullmatch(r"[a-z0-9_-]+\.(txt|bin)", name):
                raise ValueError("invalid example input file")
            (app / name).write_bytes(contents.encode("utf-8"))
        program = body if re.search(r"^module ", body, re.M) else f"module {project};\n" + body
        source.write_text(program, encoding="utf-8")
        for command in ("check", "build"):
            result = invoke(app, compiler, command, status=int(kind == "error"))
            if kind == "error":
                first = result.stderr.partition("\n")[0]
                if not re.search(r"main\.meo:[1-9]\d*:", first) or expected not in first:
                    raise RuntimeError(f"expected {expected!r} in first diagnostic, got {first!r}")
        if kind == "stdout":
            result = invoke(app, compiler, "run", stdin=stdin)
            if result.stdout.removesuffix("\n") != expected or result.stderr:
                raise RuntimeError(f"expected {expected!r}, got {result!r}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--quick", action="store_true", help="One runnable example and one rejection")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    counts = Counter()
    for page in sorted([*(ROOT / "docs").rglob("*.md"), *(ROOT / "meow/docs").rglob("*.md")]):
        text = page.read_text(encoding="utf-8")
        for block in BLOCK.finditer(text):
            location = f"{page.relative_to(ROOT)}:{text.count(chr(10), 0, block.start()) + 1}"
            try:
                kind, project, expected, body = parse(block[1])
                if kind == "requires":
                    print("SKIP", location, expected)
                elif kind == "fixture":
                    fixture = (ROOT / expected).resolve()
                    if not fixture.is_relative_to(ROOT) or not fixture.exists():
                        raise ValueError(f"missing fixture {expected}")
                elif kind != "excerpt":
                    if args.quick and counts[kind]:
                        counts["unselected"] += 1
                        continue
                    exercise(compiler, kind, project, expected, body)
                    print("PASS", kind, location, flush=True)
                counts[kind] += 1
            except (ValueError, OSError, RuntimeError, subprocess.TimeoutExpired) as error:
                raise SystemExit(f"{location}: {error}") from error
    if not counts["stdout"] or not counts["error"]:
        raise SystemExit("expected both runnable and rejection examples")
    print("PASS documentation examples", dict(counts))


if __name__ == "__main__":
    main()
