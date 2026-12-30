"""Build the development CLI, compare its installed output and test the same sources under denial."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import re
import subprocess
import sys
import tempfile
from types import SimpleNamespace

from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.bindings.native_generation_tests import run
from tests.interop.bindings.native_author_tests import require
from tests.interop.author.bind_tests import ROOT, fingerprint

APP = ROOT / "tools/bind/meo"
HEADER = "f747adca3514ac9611d94f4eb8ced13b2bc14a510016e22b14d6d33482dde19b"


def flat_source():
    imports, bodies = set(), []
    for file in sorted((APP/"src/bindtool").glob("*.meo")):
        for line in file.read_text(encoding="utf8").splitlines():
            if line.startswith("import "):
                imports.add(line)
            elif line != "module bindtool;":
                bodies.append(line)
    return "\n".join([*sorted(imports), *bodies]) + "\n"


def build(compiler, out):
    run(sys.executable, "-B", APP/"embed.py", "--check", cwd=APP)
    run(sys.executable, "-B", APP/"data.py", "--check", cwd=APP)
    run(compiler, "build", "--locked", "--offline", cwd=APP)
    binary = APP/"build"/("bindtool"+compiler.suffix)
    require(run(compiler, "run", "--", "--help", cwd=APP).startswith("meo-bind "), "help")
    out.mkdir(parents=True, exist_ok=True)
    import shutil
    target = out / ("meo-bind"+compiler.suffix)
    shutil.copy2(binary, target.with_suffix(".new"))
    os.replace(target.with_suffix(".new"), target)
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--generated", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--contracts-only", action="store_true", help="focus tracked command probes on lifetime and discovery")
    parser.add_argument("--skip-denial", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    if compiler.suffix and not args.reference.suffix:
        args.reference = args.reference.with_suffix(compiler.suffix)
    out = args.out.resolve()
    candidate = build(compiler, out)
    with tempfile.TemporaryDirectory(prefix="author probe ") as tmp:
        root = Path(tmp).resolve()
        run(compiler, "create", "cli", "consumer", cwd=root)
        project = root/"consumer"
        for args_list, reason in [
            (["verify-constants", "header", "report", "--assertions", "a", "--finals", "b"],
             b"choose assertions or finals"),
            (["generate-package", "header", "image"], b"unported command generate-package")]:
            bad = subprocess.run([candidate, *args_list], cwd=project, capture_output=True, timeout=30)
            require(bad.returncode == 1 and not bad.stdout and reason in bad.stderr, bad)
        options = ["generate-support", "probe.h", "--slots", "2", "--prefix", "Probe"]
        run(candidate, *options, cwd=project)
        require(fingerprint(project/"probe.h") == HEADER, "installed header")
        check = root/"consume.c"
        check.write_text("""#include "probe.h"
int main(void) {
    meo_Probe_registry registry = {0};
    meo_Probe_key key;
    int item = 42;
    return !(meo_Probe_start(&registry) &&
             meo_Probe_track(&registry, 1, &item, &key) &&
             meo_Probe_lookup(&registry, 1, key) == &item &&
             meo_Probe_deleted(&registry, 1, key) &&
             !meo_Probe_lookup(&registry, 1, key));
}
""", encoding="ascii")
        consumer, settings = compile_probe(SimpleNamespace(compiler=compiler, root=root),
            "consume", check, project, args.sanitize)
        subprocess.run([consumer], env=settings, cwd=project, timeout=30, check=True)
        run(compiler, "build", cwd=project)
        run(compiler, "run", cwd=project)
        nested = "nested café/header.h"
        run(candidate, "generate-support", nested, "--prefix", "Old", "--slots", "1",
            "--prefix", "Probe", "--slots", "2", cwd=project)
        require(fingerprint(project/nested) == HEADER, "nested publication")
        for target in ["../escape.h", *(["..\\escape.h"] if os.name == "nt" else [])]:
            p = subprocess.run([candidate, "generate-support", target, *options[2:]],
                               cwd=project, capture_output=True, timeout=30)
            require(p.returncode == 1 and not (root/"escape.h").exists(), p)
        if os.name != "nt":
            link = project/"dangling.h"
            link.symlink_to(root/"missing")
            p = subprocess.run([candidate, "generate-support", link.name, *options[2:]],
                               cwd=project, capture_output=True, timeout=30)
            require(p.returncode == 1 and link.is_symlink() and not (root/"missing").exists(), p)
        alias = project/"alias.h"
        os.link(project/"probe.h", alias)
        run(candidate, "generate-support", "alias.h", "--prefix", "Other", "--slots", "1", cwd=project)
        require(fingerprint(project/"probe.h") == HEADER and fingerprint(alias) != HEADER, "linked target")
        (project/"probe.h").write_bytes(b"original")
        p = subprocess.run([candidate, *options], cwd=project, capture_output=True, timeout=30)
        require(p.returncode == 1 and b"package-local" in p.stderr and
                (project/"probe.h").read_bytes() == b"original", p)

        # Raw instrumentation supplements the actual locked application build.
        source = flat_source()
        (root/"author.meo").write_bytes(source.encode())
        run(compiler, "--emit-c", "author.meo", "program.c", cwd=root)
        probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "instrumented",
            ROOT/"tests/memory/allocations/providers/allocation_probe.c", compiler.parent/"stdlib", args.sanitize,
            "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
            "-DMEO_AST_PROFILE", "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE", "-DMEO_AUTHOR_PROBE")
        subprocess.run([sys.executable, "-B", ROOT/"tests/interop/author/bind_tests.py",
                        "--compiler", compiler, "--reference", args.reference.resolve(),
                        "--candidate", probe, "--generated", args.generated.resolve(),
                        "--inputs", args.inputs.resolve(), "--report", out/"support.json",
                        "--instrumented", "--support-only"], check=True)
        from tests.interop.author.bind_commands import exercise
        with tempfile.TemporaryDirectory(prefix="tracked author ") as tracked:
            exercise(compiler, args.reference.resolve(), probe, Path(tracked).resolve(), env, contracts_only=args.contracts_only)
        for slots in ("2", "0"):
            options[3] = slots
            def invoke(extra):
                with tempfile.TemporaryDirectory(dir=root) as fresh:
                    p = subprocess.run([probe, *options], env=dict(env, **extra), cwd=fresh,
                                       capture_output=True, timeout=30)
                    files = list(Path(fresh).iterdir())
                    require(b"final 0" in p.stderr and b"Sanitizer" not in p.stderr and
                            p.returncode in (0, 1) and not p.stdout, p)
                    if p.returncode:
                        require(not files and (b"native review:" in p.stderr or b"MEO " in p.stderr), p)
                    else:
                        require(slots == "2" and len(files) == 1 and fingerprint(files[0]) == HEADER, p)
                    return p
            p = invoke({})
            require(p.returncode == int(slots == "0"), p)
            count = int(re.search(rb"allocation attempts (\d+)", p.stderr)[1])
            require(count > 0, count)
            if not args.skip_denial:
                for i in range(1, count+1):
                    invoke({"MEO_DENY": str(i)})
                    invoke({"MEO_DENY": str(i), "MEO_REPEAT": "repeat"})
            require(invoke({}).returncode == p.returncode, "retry")
            print("PASS slots", slots, p.stderr.decode().strip(), flush=True)


if __name__ == "__main__":
    main()
