"""Release and debug projects, raw lifetime ledger, optional bounded localhost requests."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parents[4]))
from tests import TESTS

import argparse
import json
import os
import re
import socket
import sqlite3
import subprocess
import sys
import tempfile
import time

from meow.tests.integration.graphics.sdl import ROOT, LIB, toolchain
from meow.tests.integration.graphics.nuklear import run
from meow.tests.integration.graphics.workbench import environment, run as run_ui
from meow.applications.prepare26 import create, PROJECTS

FIX = ROOT / "meow/tests/integration/database/database"


def ledger(work, c, vendor):
    sql, ann = vendor / "sqlite", vendor / "genann"
    files = [sql / "src/sqlite/api.meo", ann / "src/genann/api.meo", FIX / "data.meo"]
    src = work / "data.meo"
    src.write_text("\n".join(re.sub(r"^module \w+;", "", f.read_text(encoding="utf8"))
                             for f in files), encoding="utf8")
    header = work / "data.h"
    header.write_text((sql/"native/db.h").read_text() + "\n" + (ann/"native/model.h").read_text() + '\nvoid data_track(void);\nvoid data_deny(void);\n')
    run(work, c, "--emit-c", "--c-header", header, src, work / "program.c")
    exe = work / ("tracked" + c.suffix)
    run(work, *toolchain(c), "-I", sql / "native", "-I", ann / "native", "-I", work,
        "-I", c.parent / "stdlib", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
        "-DMEO_COUNT_ATTEMPTS", "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE",
        FIX / "data.c", TESTS / "memory/allocations/providers/allocation_probe.c", sql / "sdk/sqlite.a", "-lm", "-o", exe)

    def check(*args):
        p = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=20)
        if (p.returncode not in (0, 1) or (len(args) < 2 and p.returncode)
                or (p.returncode and not re.search(
                    r"^MEO .*?(allocation failed|weak handle acquisition failed|exception storage failed|OutOfMemoryException)",
                    p.stderr, re.M))
                or not re.search(r"owners 0 SQLite peak \d+ final 0", p.stderr)
                or not re.search(r"peak \d+ final 0", re.sub(r"owners .*", "", p.stderr))
                or re.search("Sanitizer|runtime error:|ALARM", p.stderr)):
            raise RuntimeError((args,p.returncode,p.stderr))
        return p.stderr
    out = check("count")
    print(out.strip(), flush=True)
    n = int(re.search(r"allocation attempts (\d+)", out)[1])
    assert 1 <= n <= 250
    for i in range(1,n+1):
        for mode in ("once","repeat"):
            check(str(i),mode)
    check()
    print("PASS", n*2, "allocation failures, two native denials, clean retry", flush=True)

    files[-1] = TESTS / "concurrency/tasks/scheduler/resources.meo"
    src.write_text("\n".join(re.sub(r"^module \w+;", "", f.read_text(encoding="utf8"))
                             for f in files), encoding="utf8")
    run(work, c, "--emit-c", "--c-header", header, src, work / "program.c")
    run(work, *toolchain(c), "-I", sql / "native", "-I", ann / "native", "-I", work,
        "-I", c.parent / "stdlib", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
        "-DISOLATE_PROBE", "-DMEO_WORKERS=1", "-DPROCESS_ARGUMENT_PROBE",
        FIX / "data.c", TESTS / "memory/allocations/providers/allocation_probe.c", sql / "sdk/sqlite.a", "-lm", "-o", exe)
    print("PASS cancelled database and model owner", check().strip(), flush=True)


def service(app, exe, tag, solo=None):
    db = app / (tag + ".db")
    address = "127.0.0.1"
    with socket.socket() as reserved:
        reserved.bind((address,0))
        port = reserved.getsockname()[1]
    p = subprocess.Popen([exe, db, str(port)], cwd=app, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        end = time.monotonic()+6
        while True:
            try:
                first = socket.create_connection((address,port),timeout=3)
                break
            except ConnectionRefusedError:
                if p.poll() is not None or time.monotonic()>end:
                    raise RuntimeError("listener did not start",p.poll())
                time.sleep(.02)
        if solo:
            with first:
                first.sendall(solo)
                response = b""
                while part := first.recv(1024):
                    response += part
            out, err = p.communicate(timeout=5)
            assert p.returncode == 0 and not err, (p.returncode, err)
            event = "served" if solo.startswith(b"GET ") else "rejected"
            assert [(e["event"], e["slot"]) for e in map(json.loads, out.splitlines())] == [
                ("listening", 0), ("draining", 1), (event, 1), ("stopped", 0)], out
            if event == "served":
                assert response.startswith(b"HTTP/1.1 200") and response.endswith(b'\r\n\r\n{"count":1}')
            else:
                assert response == b""
            return
        with first, socket.create_connection((address,port),timeout=3) as fast:
            first.sendall(b"GET /notes HTTP/1.1\r\nHost:")
            fast.sendall(b"POST /notes HTTP/1.1\r\nHost: localhost\r\nContent-Length: 4\r\n\r\nte")
            fast.sendall(b"st")
            response = b""
            while True:
                part = fast.recv(1024)
                if not part:
                    break
                response += part
            assert response.endswith(b'\r\n\r\n{"count":1}') and response.startswith(b"HTTP/1.1 200")
            assert p.poll() is None
            with socket.socket() as third:
                third.settimeout(3)
                assert third.connect_ex((address,port)) != 0
            assert first.recv(1) == b""
        out,err = p.communicate(timeout=5)
        assert p.returncode == 0 and not err, (p.returncode,err)
        logs = [json.loads(s) for s in out.splitlines()]
        assert [(r["event"],r["slot"]) for r in logs] == [
            ("listening",0), ("draining",2), ("served",2), ("cancelled",1), ("stopped",0)], logs
        con = sqlite3.connect(db)
        try:
            assert con.execute("SELECT body FROM notes").fetchall() == [("test",)]
        finally:
            con.close()
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        p.stdout.close()
        p.stderr.close()


def request_jobs(app, compiler, main, source, exe):
    # Run last, after checking rollback against the real server executable.
    # Keep the server code in the project, but never enter its listener.
    probe = r'''
Job? chunk(weak Request requestView, int64 slotValue, string dataValue) {
    own NativeBuffer bytesOwner = new NativeBuffer(dataValue.byteLength());
    weak NativeBuffer bytesView = bytesOwner;
    int64 nValue = text.encodeUtf8(dataValue, bytesView, 0);
    return readJob(requestView, bytesView, nValue, slotValue);
}

void expectJob(Job? resultValue, int64 slotValue, bool save, string bodyValue) {
    Job jobValue = resultValue ?? throw notes.NoteError("missing job");
    if (jobValue.slotValue != slotValue || jobValue.save != save || jobValue.bodyValue != bodyValue) {
        throw notes.NoteError("wrong job");
    }
}

void main() {
    own Request saveOwner = new Request();
    weak Request saveView = &saveOwner;
    if (chunk(saveView, 2, "POST /notes HTTP/1.1\r\nHost:") != null) {
        throw notes.NoteError("partial head");
    }
    if (chunk(saveView, 2, " localhost\r\nContent-Length: 4\r\n\r\nte") != null) {
        throw notes.NoteError("partial body");
    }
    own Request fetch = new Request();
    weak Request fetchView = &fetch;
    expectJob(chunk(fetchView, 1, "GET /notes HTTP/1.1\r\nHost: localhost\r\n\r\n"), 1, false, "");
    expectJob(chunk(saveView, 2, "st"), 2, true, "test");
    own Request emptyOwner = new Request();
    weak Request emptyView = &emptyOwner;
    expectJob(chunk(emptyView, 1, "POST /notes HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\n\r\n"), 1, true, "");
    own Request otherOwner = new Request();
    weak Request otherView = &otherOwner;
    expectJob(chunk(otherView, 2, "POST /other HTTP/1.1\r\nHost: localhost\r\nContent-Length: 1\r\n\r\nx"), 2, false, "");
    print("request jobs OK");
}
'''
    try:
        if source.count(b"void main()") != 1:
            raise RuntimeError("expected one note_service entry point")
        main.write_bytes(source.replace(b"void main()", b"void liveService()", 1) + probe.encode("utf8"))
        run(app, compiler, "build")
        result = run(app, compiler, "run")
        if result != "request jobs OK":
            raise RuntimeError(("release note_service request jobs", result))
        run(app, compiler, "build", "--debug")
        debug = run(app, exe.parent / "debug" / exe.name)
        if debug != result:
            raise RuntimeError(("debug note_service request jobs", debug))
    finally:
        main.write_bytes(source)
    print("PASS offline note service request jobs in release and debug", flush=True)


def projects(work, c, data, gui, live):
    for name in PROJECTS:
        app = create(work,c,name,data,gui)
        run(app,c,"check")
        run(app,c,"build")
        run(app,c,"build","--debug")
        exe = app / "build" / (name+c.suffix)
        for tag, binary in [("release",exe), ("debug",exe.parent/"debug"/exe.name)]:
            def launch(*args):
                command = [c,"run","--"] if tag=="release" else [binary]
                if name=="workbench":
                    return run_ui(app, *command, *args, env=environment(app / "vendor/sdl/sdk" / LIB))
                return run(app, *command, *args)
            if name=="notebook":
                db=tag+" snow 雪.db"
                assert launch(db,"verify")=="0"
                assert run(app,binary,db,"add","x' 雪")=="1 x' 雪"
                assert run(app,binary,db,"list")=="1 x' 雪"
            elif name=="workbench":
                a,b=tag+" A.db",tag+" B.db"
                assert launch(a,b,"--demo")=="database closed"
                for path,expected in [(a,[]),(b,[("trial",)])]:
                    con=sqlite3.connect(app/path)
                    try:
                        assert con.execute("SELECT body FROM notes").fetchall()==expected
                    finally:
                        con.close()
            elif name=="numerical":
                for x,y,v in [(1,0,3.25),(0,0,1.25),(0,1,-.5),(1,1,.25)]:
                    assert float(launch("weights.csv",str(x),str(y)))==v
                (app/"bad.csv").write_text("1,2")
                assert "ShapeError" in run(app,binary,"bad.csv",reject=True)
            elif name=="inference":
                out=launch("weights.csv").splitlines()
                assert list(map(float,out[:4]))==[1.25,3.25,-.5,.25]
                print(tag,out[4],flush=True)
            elif live:
                service(app,binary,tag)
                service(app,binary,tag,b"GET /notes HTTP/1.1\r\nHost: localhost\r\n\r\n")
                service(app,binary,tag,b"broken\r\n\r\n")
        if name=="note_service" and not live:
            print("SKIP loopback (requires --live)")
        old=exe.read_bytes()
        main=app/"src"/name/"main.meo"
        source=main.read_bytes()
        main.write_text("module "+name+";\nvoid main() { missing(); }\n")
        assert "missing" in run(app,c,"build",reject=True) and exe.read_bytes()==old
        print("PASS release, debug and rollback",name,flush=True)
        if name=="note_service":
            request_jobs(app, c, main, source, exe)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for opt in ("compiler","data","gui"):
        p.add_argument("--"+opt,type=Path,required=True)
    p.add_argument("--live",action="store_true")
    p.add_argument("--only",choices=["ledger","projects"])
    a=p.parse_args()
    os.environ.update(SDL_VIDEO_DRIVER="dummy",SDL_RENDER_DRIVER="software")
    with tempfile.TemporaryDirectory(prefix="Meo data projects ") as tmp:
        if a.only!="projects":
            ledger(Path(tmp),a.compiler.resolve(),a.data.resolve())
        if a.only!="ledger":
            projects(Path(tmp),a.compiler.resolve(),a.data.resolve(),a.gui.resolve(),a.live)
