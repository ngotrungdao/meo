"""Phase 21.4 real project, scoped interruption, verified publication and cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace

from tests.interop.author.bind_candidate import flat_source, run, require, compile_probe, ROOT

HERE = ROOT/"tests/interop/author/bind"
HELPER = r"""import os, sys, time
assert sys.argv[2:] == ["", "two words", 'quoted"é\\'], sys.argv
assert os.path.basename(os.getcwd()) == "child"
assert os.environ["ZERO_AR_DATE"] == "1"
assert os.environ["MEO_CHILD_VALUE"] == "café=ok"
assert not any(key in os.environ for key in ("CPATH","C_INCLUDE_PATH","CPLUS_INCLUDE_PATH","LIBRARY_PATH"))
assert sys.stdin.buffer.read() == b"\xff\0\n"
mode = sys.argv[1]
if mode in ("timeout", "interrupted"):
    if mode == "interrupted":
        import subprocess
        proc = subprocess.Popen([sys.executable, "descendant.py"], stdout=subprocess.PIPE)
        assert proc.stdout.readline() == b"locked\n"
    sys.stdout.buffer.write(b"ready")
    sys.stdout.flush()
    time.sleep(10)
    sys.exit(8)
sys.stdout.buffer.write(b"\xff\0\n"+b"Z"*16381)
for i in range(8):
    sys.stderr.buffer.write(b"\x80"*16384)
    if i:
        sys.stdout.buffer.write(b"Z"*16384)
if mode == "outLimit":
    sys.stdout.buffer.write(b"+")
if mode == "errLimit":
    sys.stderr.buffer.write(b"+")
sys.exit(7)
"""


LOCK = r"""
import os, sys, time
with open("locked", "r+b") as entry:
    if os.name == "nt":
        import msvcrt
        msvcrt.locking(entry.fileno(), msvcrt.LK_NBLCK, 1)
    else:
        import fcntl
        fcntl.flock(entry, fcntl.LOCK_EX | fcntl.LOCK_NB)
    print("locked", flush=True)
    if len(sys.argv) == 1:
        time.sleep(10)
"""


def workspace(compiler, root, sanitize):
    exe, settings = compile_probe(SimpleNamespace(compiler=compiler, root=root), "workspace",
        HERE/"workspace.c", compiler.parent/"stdlib", sanitize)
    folder = root/"native"
    folder.mkdir()
    (folder/"current").write_bytes(b"prior")
    p = subprocess.run([exe], cwd=folder, capture_output=True, timeout=20, env=settings)
    require(p.returncode == 0 and not p.stderr and (folder/"current").read_bytes() == b"prior" and
            (folder/"root/dir/file").read_bytes() == b"foreign" and
            {f.relative_to(folder).as_posix() for f in folder.rglob("*")} ==
            {"root","root/dir","root/dir/file","old","current"}, p)
    print("PASS access denial, collision, changed identity, reverse cleanup and cross-volume refusal", flush=True)


def verify(compiler, root, sanitize, projects_only):
    source = flat_source().replace("void main()", "void authorMain()")+ (HERE/"host.meo").read_text(encoding="utf8")
    run(compiler, "create", "cli", "hostcheck", cwd=root)
    app = root/"hostcheck"
    (app/"src/hostcheck/main.meo").write_bytes(("module hostcheck;\n"+source).encode())
    (app/"child").mkdir()
    (app/"child/helper.py").write_bytes(HELPER.encode())
    (app/"child/descendant.py").write_bytes(LOCK.encode())
    (app/"child/locked").write_bytes(b"x")
    (app/"source").write_bytes(b"original")
    (app/"unrelated").write_bytes(b"keep")
    os.link(app/"unrelated", app/"linked")
    for key, path in [("python",sys.executable), ("compiler",compiler),
                      ("clang",compiler.parent/"llvm/bin"/("clang"+compiler.suffix))]:
        (app/(key+".path")).write_bytes(str(path).encode())
    clean = dict(os.environ)
    clean.pop("MEO_CLANG", None)
    run(compiler, "build", cwd=app, env=clean)
    env = dict(clean, CPATH="forbidden", C_INCLUDE_PATH="forbidden", CPLUS_INCLUDE_PATH="forbidden",
               LIBRARY_PATH="forbidden", ZERO_AR_DATE="parent", MEO_CHILD_VALUE="café=ok")
    # Keep compiler flags out of the build environment. The second invocation
    # exercises removal of the four include and library environment variables.
    primary = dict(clean, ZERO_AR_DATE="parent", MEO_CHILD_VALUE="café=ok")
    require(run(compiler, "run", cwd=app, env=primary) == "ok", "host project")
    exe = app/"build"/("hostcheck"+compiler.suffix)
    (app/"output").unlink()
    require(run(exe, cwd=app, env=env) == "ok", "filtered environment")
    require(run(exe, "override", cwd=app, env=dict(env,MEO_CLANG="bad")) == "ok", "compiler override")
    require((app/"output").read_bytes() == b"original" and (app/"unrelated").read_bytes() == b"keep"
            and not list(app.glob(".stage-*")) and not (app/"pending-image").exists() and not (root/"outside").exists(), "cleanup and publication")
    print("PASS project, binary pipes, argv, environment, limits, timeout, publication and workspace", flush=True)
    if projects_only:
        return
    workspace(compiler, root, sanitize)
    raw = root/"host.meo"
    raw.write_bytes(source.encode())
    run(compiler, "--emit-c", raw, root/"program.c", cwd=root)
    swap, swap_env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "replace-read",
        HERE/"replace_read.c", compiler.parent/"stdlib", sanitize,
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DPROCESS_ARGUMENT_PROBE", "-DMEO_TRACK_REALLOC")
    case = root/"replace-read-files"
    case.mkdir()
    for filename, raw_bytes in (("source", b"original"), ("next", b"original"), ("output", b"prior")):
        (case/filename).write_bytes(raw_bytes)
    checked = subprocess.run([swap, "replace"], cwd=case, capture_output=True, env=swap_env, timeout=30)
    require(checked.returncode == 0 and b"final 0" in checked.stderr and b"Sanitizer" not in checked.stderr
            and b"runtime error:" not in checked.stderr and
            {file.name:file.read_bytes() for file in case.iterdir()} ==
            {"source":b"original","prior-source":b"original","output":b"original"}, checked)
    print("PASS same-content replacement during read, previous output and retry",flush=True)
    probe, settings = compile_probe(SimpleNamespace(compiler=compiler, root=root), "interrupt",
        TESTS / "memory/allocations/providers/allocation_probe.c", compiler.parent/"stdlib", sanitize,
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
        "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE", "-DMEO_AUTHOR_PROBE", "-DMEO_TEST_INTERRUPT")
    env.update({k:v for k,v in settings.items() if k.endswith("SAN_OPTIONS")})
    def invoke(mode, **extra):
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" and mode != "work" else 0
        p = subprocess.run([probe, mode], cwd=app, env=dict(env, BIND_STEP=mode, **extra), creationflags=flags,
                           timeout=25, capture_output=True)
        require(b"final 0" in p.stderr and b"Sanitizer" not in p.stderr and b"runtime error:" not in p.stderr
                and b"cleanup failed" not in p.stderr and not list(app.glob(".stage-*")) and not (app/"pending-image").exists(), p)
        return p

    (app/"output").write_bytes(b"prior")
    for mode in ("before", "after", "drain", "publish"):
        p = invoke(mode)
        require(p.returncode == 0 and p.stdout == b"ok" and (app/"output").read_bytes() == b"prior", p)
        if mode != "publish":
            require(p.stderr.count(b"drops=") == 1 and
                    f"starts={int(mode != 'before')} drops=1".encode() in p.stderr, p)
        if mode == "drain":
            deadline = time.monotonic()+3
            while True:
                check = subprocess.run([sys.executable, "descendant.py", "check"], cwd=app/"child",
                                       capture_output=True, timeout=5)
                if check.returncode == 0:
                    break
                require(time.monotonic() < deadline, ("descendant retained file lock", check))
                time.sleep(0.05)
        print("PASS interrupt", mode, flush=True)
    good = invoke("work")
    require(good.returncode == 0, good)
    count = int(re.search(rb"allocation attempts (\d+)", good.stderr)[1])
    require(count > 0, good)
    for i in range(1, count+1):
        for repeat in ("once", "repeat"):
            p = invoke("work", MEO_DENY=str(i), MEO_REPEAT=repeat)
            require(p.returncode in (0, 1) and b"'HostFailure'" not in p.stderr, p)
    require(invoke("work").returncode == 0, "workspace retry")
    print("PASS workspace allocation denial and retry", count, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--projects-only", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="author host ") as folder:
        verify(args.compiler.resolve(strict=True), Path(folder).resolve(), args.sanitize, args.projects_only)
