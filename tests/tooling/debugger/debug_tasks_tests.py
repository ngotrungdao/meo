"""Real-project task observation, cancellation, detach and shutdown probes."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import subprocess
import tempfile
import time

from tests.tooling.debugger.debug_engine_probe import Dap
from tests.tooling.debugger.debug_evaluate_tests import INITIALIZE

# Use the scheduler's own heap accounting. Its allocator charges headers
# and must remain installed for channel objects and worker teardown.
NATIVE = r"""
#include <stdio.h>
static int64_t order;
static size_t snapshot;
static void recordNote(int64_t n) { order = order * 10 + n; }
static void checkExit(void) {
    if (meo_main_heap.bytes || meo_process_heap.bytes || order != 1234567) abort();
    FILE *out = fopen("shutdown.txt", "w");
    if (!out) abort();
    fprintf(out, "%lld %zu", (long long)order, meo_process_heap.bytes);
    if (fclose(out)) abort();
}
static void checkpoint(void) {
    if (atexit(checkExit)) abort();
    snapshot = __atomic_load_n(&meo_main_heap.bytes, __ATOMIC_RELAXED);
}
static void verifyPause(void) {
    if (!snapshot || snapshot != __atomic_load_n(&meo_main_heap.bytes, __ATOMIC_RELAXED)) abort();
}
"""

SOURCE = """module task_probe;
import std.console { print };
extern "C" void checkpoint();
extern "C" void verifyPause();
extern "C" void recordNote(int64 nValue);
void note(int64 nValue) { unsafe { recordNote(nValue); } }

void waitHere(Receiver<string> rx, int64 depthValue) {
    if (depthValue > 0) {
        waitHere(rx, depthValue - 1);
        return;
    }
    string lineValue = "unchanged";
    int64 sampleValue = -42;
    own Channel<int64> probe = new Channel<int64>(1, 128);
    Receiver<int64> reader = probe.receiver();
    Sender<int64> writer = probe.sender();
    ReceiveResult<int64> emptyResult = reader.tryReceive();
    writer.trySend(0);
    ReceiveResult<int64> zeroResult = reader.tryReceive();
    bool flagValue = true;
    note(1);
    ReceiveResult<string> delivery1 = rx.receive(); if (delivery1.status == ChannelStatus.Received) { lineValue = delivery1.value; }
    note(9);
}
void main() {
    own Channel<string> jobsOwner = new Channel<string>(0, 8);
    Sender<string> tx = jobsOwner.sender();
    Receiver<string> rx = jobsOwner.receiver();
    {
        own Task<void> workerOwner = async {
            try {
                try { waitHere(rx, 4); }
                finally {
                    note(3);
                }
            } finally { note(4); }
        };
        yield();
        unsafe {
            checkpoint();
            verifyPause();
        }
        note(2);
    }
    yield();
    if (tx.trySend("x") == ChannelStatus.Full) { note(5); }
    own Task<void> finish = async {
        note(6);
        yield();
    };
    await finish;
    note(7);
    print("done");
}
"""


ISOLATES = """module task_probe;
import std.console { print };

void main() {
    own Channel<string> jobsOwner = new Channel<string>(0, 8);
    Sender<string> tx = jobsOwner.sender();
    Receiver<string> rx = jobsOwner.receiver();
    own Isolate<void> peerOwner = isolate {
        string received = "";
        ReceiveResult<string> delivery2 = rx.receive(); if (delivery2.status == ChannelStatus.Received) { received = delivery2.value; }
        atomic {
            print(received);
        }
    };
    tx.send("ready");
    await peerOwner;
    print("done");
}
"""


def receipt(project):
    path = project / "shutdown.txt"
    for _ in range(100):
        if path.exists() and path.read_text() == "1234567 0":
            path.unlink()
            return
        time.sleep(.05)
    raise AssertionError("missing clean shutdown or incorrect cancellation order")


def detach(dap):
    # A successful DAP response alone does not prove Windows kept the
    # detached child alive. Hold its process handle across adapter shutdown.
    handle = None
    if os.name == "nt":
        import ctypes
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.OpenProcess.restype = ctypes.c_void_p
        pid = dap.event("process")["body"]["systemProcessId"]
        handle = ctypes.c_void_p(kernel.OpenProcess(0x101000, False, pid))  # synchronize, query limited
        if not handle:
            raise ctypes.WinError(ctypes.get_last_error())
    try:
        assert dap.response(dap.send("disconnect", {"terminateDebuggee": False}))["success"]
        assert dap.process.wait(timeout=30) == 0
        if handle:
            assert kernel.WaitForSingleObject(handle, 5000) == 0, "detached process did not exit"
            code = ctypes.c_uint32()
            if not kernel.GetExitCodeProcess(handle, ctypes.byref(code)):
                raise ctypes.WinError(ctypes.get_last_error())
            assert code.value == 0, f"detached process exited with 0x{code.value:08x}"
    finally:
        if handle:
            kernel.CloseHandle(handle)


def variables(dap, item):
    reply = dap.response(dap.send("variables", {"variablesReference": item["variablesReference"]}))
    assert reply["success"] and reply["command"] == "variables", reply
    return reply["body"]["variables"]


def observe(compiler, project, source, mode, *, baseline=False, profile=False):
    isolate = mode == "isolate"
    program = ISOLATES if isolate else SOURCE
    os.environ["MEO_DEBUG_RAW_C"] = "0"
    os.environ["MEO_DEBUG_OWNERSHIP"] = str(int(mode == "paused"))
    os.environ["MEO_DEBUG_TASKS"] = str(int(mode != "disabled"))
    os.environ["MEO_DEBUG_OWNERSHIP_PROFILE"] = str(int(profile))
    log = project.parent / "dap.log"
    dap = Dap([str(compiler), "debug", "--dap"], project, log)
    try:
        dap.response(dap.send("initialize", INITIALIZE))
        launch = dap.send("launch", {"program": str(source), "cwd": str(project)})
        dap.event("initialized", timeout=120)
        stops = ["verifyPause();", "note(3);", "note(6);", "note(7);"]
        if isolate:
            stops = ["tx.send", "print(received)", 'print("done")']
        elif mode == "detach":
            stops = stops[:1]
        lines = [next(i for i, s in enumerate(program.splitlines(), 1)
                      if s.strip().startswith(marker) or ("finally { " + marker) in s)
                 for marker in stops]
        points = dap.response(dap.send("setBreakpoints", {
            "source": {"path": str(source)}, "breakpoints": [{"line": line} for line in lines]
        }))["body"]["breakpoints"]
        assert len(points) == len(stops) and all(p["verified"] for p in points), points
        dap.response(dap.send("configurationDone", {}))
        dap.response(launch)
        previous = []
        for stage, line in enumerate(lines):
            thread = dap.event("stopped")["body"]["threadId"]
            top = dap.response(dap.send("stackTrace", {"threadId": thread}))["body"]["stackFrames"][0]
            assert top["line"] == line, top
            for old in previous:
                reply = dap.response(dap.send("variables", {"variablesReference": old}))
                assert not reply["success"] and "Stale" in reply["message"], reply
            before = time.perf_counter()
            scopes = dap.response(dap.send("scopes", {"frameId": top["id"]}))["body"]["scopes"]
            task = next((s for s in scopes if s["name"] == "Meo tasks"), None)
            assert bool(task) == (mode != "disabled"), scopes
            if task:
                rows = variables(dap, task)
                assert "running" in rows[0]["value"], rows
                previous = [task["variablesReference"]]
                if isolate:
                    if stage == 0:
                        assert "other isolate" in rows[1]["value"] and "isolate #2, parent #1" in rows[1]["value"], rows
                        assert variables(dap, rows[1])[0]["value"] == "unavailable"
                    elif stage == 1:
                        assert len(rows) == 1 and rows[0]["name"] == "Task #2", rows
                        assert "isolate #2, parent #1, atomic" in rows[0]["value"], rows
                    else:
                        assert "completed, isolate #2" in rows[1]["value"], rows
                elif stage == 0:
                    worker = rows[1]
                    assert worker["name"] == "Task #2" and "waiting on channel, isolate #1, parent #1" in worker["value"], rows
                    frames = variables(dap, worker)
                    assert "waitHere" in frames[0]["name"], frames
                    if baseline:
                        assert frames[-1]["value"] == "truncated", frames
                    else:
                        assert len(frames) >= 6, frames
                    assert "main.meo:" + str(SOURCE[:SOURCE.index("rx.receive")].count("\n")+1) in frames[0]["value"], frames
                    values = {v["name"]: v for v in variables(dap, frames[0])}
                    assert values["sampleValue"]["value"] == "-42" and values["flagValue"]["value"] == "true", values
                    if mode == "paused":
                        assert values["sampleValue"]["meoOwnership"] == "value", values
                    if not baseline:
                        empty = variables(dap, values["emptyResult"])
                        assert [v["name"] for v in empty] == ["status"], empty
                        zero = {v["name"]: v["value"] for v in variables(dap, values["zeroResult"])}
                        assert zero.get("value") == "0", zero
                    if profile:
                        print("first task inspection %.3f ms" % ((time.perf_counter()-before)*1000))
                    previous.extend([worker["variablesReference"], frames[0]["variablesReference"]])
                elif stage == 1:
                    assert "cancellation pending" in rows[0]["value"], rows
                    assert variables(dap, rows[0])[0]["value"] == "unavailable"
                elif stage == 2:
                    assert rows[0]["name"] == "Task #3" and "awaiting #3" in rows[1]["value"], rows
                    assert "cancelled" in rows[2]["value"], rows
                else:
                    assert "completed" in rows[1]["value"], rows
                    assert variables(dap, rows[1])[0]["value"] == "completed"
            if mode == "detach":
                break
            assert dap.response(dap.send("continue", {"threadId": thread}))["success"]
        if mode != "detach":
            assert dap.event("exited")["body"]["exitCode"] == 0
            assert any("done" in m["body"]["output"] for m in dap.pending if m.get("event") == "output")
            assert dap.response(dap.send("disconnect", {"terminateDebuggee": False}))["success"]
            assert dap.process.wait(timeout=30) == 0
        else:
            detach(dap)
        if profile:
            print("\n".join(s for s in log.read_text(errors="replace").splitlines() if s.startswith("tasks ")))
        if not isolate:
            receipt(project)
    except Exception:
        print(mode, log.read_text(errors="replace")[-1600:], str(dap.history[-2:])[-1400:])
        raise
    finally:
        dap.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    parser.add_argument("--compare", type=Path, help="Compare the original 13.14 driver on this host")
    parser.add_argument("--profile", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    with tempfile.TemporaryDirectory(prefix="meo-tasks-") as directory:
        work = Path(directory)
        subprocess.run([compiler, "create", "cli", "task_probe"], cwd=work, check=True)
        project = work / "task_probe"
        source = project / "src/task_probe/main.meo"
        source.write_text(SOURCE, encoding="utf8")
        with (project / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write('\n[native]\nsource="ledger.h"\n')
        (project / "ledger.h").write_text(NATIVE, encoding="utf8")
        normal = subprocess.run([compiler, "run"], cwd=project, capture_output=True, text=True)
        assert normal.returncode == 0 and "done" in normal.stdout, normal
        receipt(project)
        if args.compare:
            print("13.14")
            observe(args.compare.resolve(), project, source, "paused", baseline=True, profile=True)
            print("current")
        for mode in ("paused", "disabled", "detach"):
            observe(compiler, project, source, mode,
                    profile=bool((args.profile or args.compare) and mode == "paused"))
        source.write_text(ISOLATES, encoding="utf8")
        observe(compiler, project, source, "isolate")
        print("PASS isolate proxy, child atomic stop, teardown and isolation")
        print("PASS logical tasks, waits, scalar locals, cancellation, stale handles, detach and clean shutdown")


if __name__ == "__main__":
    main()
