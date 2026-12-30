"""Wave B installed projects, CLI comparison, structured logs and cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from datetime import datetime
import json
import subprocess
import tempfile

from tests.stdlib.utilities.codec_tests import HERE, allocations, command, require

SOURCE = HERE / "stdlib/utilities/codec" / "wave_b.meo"


def oracle():
    lines = ["void oracle() {"]
    for value in (9.99, 2.5, 0.00009999, -0.0, 1.25, 1.0e-300, 1.0e250, 2.675):
        for digits in (0, 2, 64):
            for name, spec in (("fixed", "f"), ("scientific", "e")):
                expected = format(value, f".{digits}{spec}")
                lines.append(f'testing.equalText("{expected}", format.{name}({value!r}, {digits}));')
    return "\n".join(lines + ["}"])


def projects(compiler, root):
    command(root, compiler, "create", "cli", "waveb")
    app = root / "waveb"
    main = app / "src/waveb/main.meo"
    source = SOURCE.read_text(encoding="utf-8-sig").replace("void main() {", "void main() {\n    oracle();")
    main.write_bytes(("module waveb;\n" + source + "\n" + oracle()).encode())
    command(app, compiler, "build")
    require(command(app, compiler, "run") == b"wave-ok", "release")
    command(app, compiler, "build", "--debug")
    exe = "waveb" + compiler.suffix
    require(command(app, app / "build/debug" / exe) == b"wave-ok", "debug")
    print("PASS installed project and independent decimal vectors", flush=True)
    main.write_bytes(SOURCE.with_name("service.meo").read_bytes())
    command(app, compiler, "build")

    def invoke(*args, ok=False):
        p = subprocess.run(args, cwd=app, capture_output=True, timeout=120)
        require((p.returncode == 0) == ok, p)
        return p.stdout + p.stderr

    args = ["generate-support", "support.h", "--prefix", "Probe", "--slots", "2"]
    p = subprocess.run([compiler, "run", "--", *args], cwd=app, capture_output=True, timeout=120)
    require(p.returncode == 0, p)
    for stream, expected in ((p.stdout, ["output"]), (p.stderr, ["error"]),
                             ((app / "events.jsonl").read_bytes(), ["first", "second"])):
        rows = [json.loads(line) for line in stream.splitlines() if line.startswith(b"{")]
        require([r["message"] for r in rows] == expected and b"never-print" not in stream, stream)
        for row in rows:
            require(row["fields"] == {"token": "[redacted]", "name": "A\nB"}, row)
            datetime.fromisoformat(row["time"].replace("Z", "+00:00"))
    require(not list(app.glob(".stage-*")), "fixture tree leaked")
    tool = compiler.with_name("meo-bind" + compiler.suffix)
    command(app, tool, *args)
    require((app / "support.h").stat().st_size > 0, "support")
    program = app / "build" / exe
    for binary in (program, tool):
        invoke(binary, *args[:-1])
    require(b"--slots" in command(app, program, "--help"), "help")
    invoke(program, *args, "--bad")
    invoke(program, *args, "--slots=2")
    test = app / "src/waveb_test/main.meo"
    test.parent.mkdir()
    body = "module waveb_test;\nimport std.testing;\npublic bool test_ok() { testing.equal(3, 3); return true; }\n"
    test.write_text(body)
    require(b"PASS waveb_test::test_ok" in command(app, compiler, "test"), "test")
    test.write_text(body.replace("3, 3", "3, 4"))
    failure = invoke(compiler, "test")
    require(b"expected 3, got 4" in failure, failure)
    print("PASS CLI, fixtures, assertions and structured logs", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        projects(compiler, root)
        allocations(compiler, root, args.sanitize, SOURCE, "Wave B")
        allocations(compiler, root, args.sanitize, SOURCE.with_name("cleanup_b.meo"), "Fixture and log")
