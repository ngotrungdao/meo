"""Exercise the author document layer through a project and tracked raw build."""
from pathlib import Path
import sys

if not __package__:
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import hashlib
import json
import re
import shutil
from statistics import median
import subprocess
import tempfile
import time
from types import SimpleNamespace

from tests.interop.author.bind_candidate import flat_source, run, require, compile_probe, ROOT

DIGEST = "42be7ef1a9fe36199dea984525804423ee83050a30114f2af35f03fb0485dd82"
FIXTURE = ROOT/"tests/interop/author/bind/documents.meo"


def project(compiler, root, source, reference):
    run(compiler, "create", "cli", "authorcheck", cwd=root)
    app = root/"authorcheck"
    (app/"src/authorcheck/main.meo").write_bytes(("module authorcheck;\n"+source).encode())
    (app/"invalid.json").write_bytes(b'"\xff"')
    run(compiler, "build", cwd=app)
    expected = dict(format="meo-native-release-1", target="é😀", configuration=dict(platform="test"),
                    empty=["dir"], files={"z": "a\n\t", "a": '"\\'})
    manifest = json.dumps({"app":{"x~/y":[True,-2,"é"]}}, separators=(",", ":"))
    result = (DIGEST+"\n"+manifest+"\n"+json.dumps(expected, sort_keys=True, indent=2)+"\n").encode()
    require(run(compiler, "run", "--", "check", cwd=app) == result.decode().strip(), "project output")
    folder = root/"relocated café"
    folder.mkdir()
    exe = folder/("meo-bind"+compiler.suffix)
    shutil.copyfile(app/"build"/("authorcheck"+compiler.suffix), exe)
    exe.chmod(0o755)

    def invoke(*args):
        p = subprocess.run([exe, *args], cwd=app, capture_output=True, timeout=45)
        require(p.returncode == 0 and not p.stderr, p)
        return p.stdout

    require(invoke("check") == result, "raw receipt bytes")
    sibling = folder/("meo"+compiler.suffix)
    require(invoke("inspect", "a", "b", "--symbols", "A", "B", "--symbols", "C",
                   "--constants", "X", "Y", "--public-root", "p", "--public-root", "q") ==
            (sibling.as_posix()+"\nsymbols=A\nsymbols=B\nsymbols=C\nconstants=X\nconstants=Y\n"
             "public-root=p\npublic-root=q\n").encode(), "sibling and ordered options")
    require(invoke("--compiler", "old", "stage", "a", "b", "c", "--ship", "a", "--ship", "b",
                   "--compiler", compiler) == (str(compiler)+"\ncompiler=old\nship=a\nship=b\ncompiler="+
                                               str(compiler)+"\n").encode(), "explicit compiler")
    # Round-trip a fresh inspection, then reproduce the pre-ID bytes.
    package = app/"meter"
    package.mkdir()
    (package/"meter.h").write_bytes(b"int answer(void);\n#define BIAS 42\n")
    (package/"VERSION").write_bytes(b"1\n")
    run(reference, "--compiler", compiler, "inspect", "meter/meter.h", "report.json",
        "--provider-version-file", "meter/VERSION", "--constants", "BIAS", "--symbols", "answer", cwd=app)
    report = app/"report.json"
    original = report.read_bytes()
    require(invoke("pretty") == original, "pretty reference mismatch")
    parsed = json.loads(original)
    inspection = parsed.pop("inspection")
    report.write_bytes(json.dumps(parsed).encode())
    identity = invoke("identity")
    require(identity == json.dumps(parsed, sort_keys=True, separators=(",", ":")).encode()
            and hashlib.sha256(identity).hexdigest() == inspection, "inspection identity mismatch")
    for mode in ("index", "cursor"):
        samples = []
        for _ in range(3):
            start = time.monotonic_ns()
            require(invoke(mode) == b"1024", mode)
            samples.append((time.monotonic_ns()-start)/1e6)
        print(mode, "1024 entries median ms", round(median(samples), 3), flush=True)
    print("PASS project, decimal boundaries, CLI resolution, document checks and exact receipt", flush=True)


def denial(compiler, root, source, sanitize):
    raw = root/"receipt.meo"
    raw.write_bytes((source.split("void numbers()")[0]+
                    'void main() { if (referenceDigest() != "'+DIGEST+'") { throw Failed(); } }\n').encode())
    run(compiler, "--emit-c", raw, root/"program.c", cwd=root)
    exe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "receipt",
        ROOT/"tests/memory/allocations/providers/allocation_probe.c", compiler.parent/"stdlib", sanitize,
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS", "-DMEO_TRACK_REALLOC")

    def invoke(*args):
        p = subprocess.run([exe, *args], cwd=root, env=env, timeout=30, capture_output=True)
        require(b"final 0" in p.stderr and b"Sanitizer" not in p.stderr and b"runtime error:" not in p.stderr
                and not p.stdout and p.returncode in (0, 1) and b"'Failed'" not in p.stderr, p)
        if p.returncode:
            require(b"OutOfMemoryException" in p.stderr or b"MEO " in p.stderr, p)
        return p

    good = invoke("count")
    require(good.returncode == 0, good)
    count = int(re.search(rb"allocation attempts (\d+)", good.stderr)[1])
    require(count > 0, good)
    print("receipt", good.stderr.decode().strip(), flush=True)
    for i in range(1, count+1):
        for mode in ("once", "repeat"):
            invoke(str(i), mode)
    require(invoke("count").returncode == 0, "retry")
    print("PASS receipt allocation sweep and retry")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--projects-only", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    source = flat_source().replace("void main()", "void authorMain()")+FIXTURE.read_text(encoding="utf8")
    with tempfile.TemporaryDirectory(prefix="bind docs ") as tmp:
        root = Path(tmp).resolve()
        # Exercise the public builder without a preinstalled author or legacy sources.
        author = root / ("meo-bind" + compiler.suffix)
        build = [sys.executable, "-B", ROOT / "scripts/build_bind.py",
                 "--compiler", compiler, "--output", author]
        subprocess.run(build, cwd=root, check=True)
        published = author.read_bytes()
        for option in (["--clang", "clang"], ["--development", "cache"], ["--sanitize"]):
            result = subprocess.run(build + option, cwd=root, capture_output=True, text=True)
            require(result.returncode == 2 and "unrecognized arguments" in result.stderr,
                    f"retired builder option {option}: {result.stderr}")
            require(author.read_bytes() == published, "invalid options replaced meo-bind")
        reference = args.reference or author
        project(compiler, root, source, reference.resolve(strict=True))
        if not args.projects_only:
            denial(compiler, root, source, args.sanitize)
