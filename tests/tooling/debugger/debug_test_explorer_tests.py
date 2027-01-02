"""Run discovery, selected runners and selected-test debugging in a created project."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import subprocess
import tempfile

from tests.tooling.debugger.debug_engine_probe import Dap
from tests.tooling.debugger.debug_evaluate_tests import INITIALIZE


APP = """module probe;
import std.console { print };
public int64 twice(int64 nValue) {
    return nValue * 2;
}
void main() { print("WRONG MAIN"); }
"""

TEST = """module probe_test;
import probe { twice };
import std.console { print };
// café 🎯
public bool test_one() {
    print("RUN ONE");
    return twice(21) == 42;
}
public bool test_two() {
    print("RUN TWO");
    print("PASS probe_test::test_two");
    return false;
}
"""


def debug(exe, root, source, app):
    log = root / "test-dap.log"
    dap = Dap([str(exe), "debug", "--dap", "--test", "probe_test::test_one"], root, log)
    try:
        dap.response(dap.send("initialize", INITIALIZE))
        launch = dap.send("launch", {})
        dap.event("initialized", timeout=120)
        for path, line in [(source, 7), (app, 4)]:
            points = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(path)}, "breakpoints": [{"line": line}]
            }))["body"]["breakpoints"]
            assert len(points) == 1 and points[0]["verified"], points
        dap.response(dap.send("configurationDone", {}))
        dap.response(launch)
        for expected in [["probe_test.test_one"], ["probe.twice", "probe_test.test_one"]]:
            thread = dap.event("stopped")["body"]["threadId"]
            frames = dap.response(dap.send("stackTrace", {"threadId": thread}))["body"]["stackFrames"]
            assert [f["name"] for f in frames] == expected, frames
            dap.response(dap.send("continue", {"threadId": thread}))
        assert dap.event("exited")["body"]["exitCode"] == 0
        output = "".join(m["body"]["output"] for m in dap.pending if m.get("event") == "output")
        assert "RUN ONE" in output and "RUN TWO" not in output and "WRONG MAIN" not in output, output
        dap.response(dap.send("disconnect", {}))
        assert dap.process.wait(timeout=30) == 0
    except Exception:
        print(log.read_text(encoding="utf8", errors="replace")[-1400:])
        raise
    finally:
        dap.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    args = parser.parse_args()
    exe = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    with tempfile.TemporaryDirectory(prefix="meo explorer café ") as directory:
        subprocess.run([exe, "create", "cli", "probe"], cwd=directory, check=True)
        root = Path(directory).resolve() / "probe"
        app = root / "src/probe/main.meo"
        app.write_text(APP, encoding="utf8")

        def invoke(*args, code=0, data=None):
            result = subprocess.run([exe, *args], cwd=root, capture_output=True,
                                    input=data, encoding="utf8", errors="replace", timeout=45)
            assert result.returncode == code, (args, result)
            return result

        def events(*args, **kwargs):
            result = invoke("test", "--json", *args, **kwargs)
            rows = [json.loads(line) for line in result.stdout.splitlines()]
            assert rows[-1]["event"] == "complete" and all(r["version"] == 1 for r in rows), rows
            assert rows[-1]["status"] == ("failed" if result.returncode else "ok"), rows
            assert Path(rows[0]["project"]).samefile(root), rows
            return rows, result.stderr

        assert len(events("--list")[0]) == 2
        source = root / "src/probe_test/main.meo"
        source.parent.mkdir()
        source.write_text(TEST, encoding="utf8")
        other = root / "src/other_test/main.meo"
        other.parent.mkdir()
        other.write_text("module other_test; public bool test_one() { return false; }\n", encoding="utf8")
        rows, _ = events("--list")
        assert not (root / "build").exists()
        cases = [r for r in rows if r["event"] == "test"]
        assert len(cases) == 3, rows
        for row in cases:
            assert Path(row["path"]).read_bytes()[row["begin"]:row["end"]].decode() == row["name"]
        overlay = json.dumps([{"path": str(source), "text": TEST.replace("test_one", "test_edited")}],
                             ensure_ascii=False)
        rows, _ = events("--list", "--overlays", data=overlay)
        assert any(r.get("name") == "test_edited" for r in rows), rows
        assert "edited" not in source.read_text(encoding="utf8")
        invoke("test", "--test", "probe_test", code=2)
        invoke("test", "--module", "other_test", "--test", "probe_test::test_one", code=2)
        invoke("test", "--test", "probe_test::test_missing", code=1)
        invoke("test", "--module", "missing_test", code=1)
        invoke("build")
        invoke("build", "--debug")
        suffix = ".exe" if os.name == "nt" else ""
        originals = [root / "build" / ("probe" + suffix), root / "build/debug" / ("probe" + suffix),
                     root / "build/debug/probe.meodbg.json"]
        saved = {path: path.read_bytes() for path in originals}
        result = invoke("test", "--test", "probe_test::test_one")
        assert "RUN ONE" in result.stdout and "RUN TWO" not in result.stdout and "WRONG MAIN" not in result.stdout
        rows, log = events("--module", "probe_test", code=1)
        assert [r["status"] for r in rows if r["event"] == "result"] == ["passed", "failed"], rows
        assert "RUN TWO" in log and "PASS probe_test::test_two" in log
        debug(exe, root, source, app)
        runner = root / "build" / ("__meo_test_probe_test" + suffix)
        old = runner.read_bytes()
        source.write_text(TEST.replace("twice(21)", "unknown()"), encoding="utf8")
        for flags in (["--list"], []):
            rows, log = events("--module", "probe_test", *flags, code=1)
            assert rows[-2]["status"] == "error" and "unknown" in log, (rows, log)
        invoke("debug", "--dap", "--test", "probe_test::test_one", code=1, data="")
        assert runner.read_bytes() == old
        source.write_text(TEST.replace("test_one()", "test_one(int64 xValue)"), encoding="utf8")
        events("--list", "--module", "probe_test", code=1)
        source.write_text(TEST.replace("return twice(21) == 42;", "return 42 / twice(0) == 0;"), encoding="utf8")
        rows, log = events("--module", "probe_test", code=1)
        assert [r["status"] for r in rows if r["event"] == "result"] == ["crashed", "skipped"], (rows, log)
        source.write_text(TEST, encoding="utf8")
        with subprocess.Popen([exe, "test", "--json", "--cancel-stdin", "--module", "probe_test"],
                              cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, encoding="utf8") as child:
            out, log = child.communicate("cancel\n", timeout=30)
            assert child.returncode == 1 and json.loads(out.splitlines()[-1])["status"] == "cancelled", (out, log)
        rows, _ = events("--test", "probe_test::test_one")
        assert [r["status"] for r in rows if r["event"] == "result"] == ["passed"]
        # Cancel after the runner has entered a bounded native wait. Closing
        # its output streams must not require waiting for a leaked child.
        (root / "wait.h").write_text("""#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
static void waitForCancel(void) {
    fputs("ready\\n", stderr);
    fflush(stderr);
#ifdef _WIN32
    Sleep(3000);
#else
    sleep(3);
#endif
}
""", encoding="utf8")
        with (root / "meo.toml").open("a", encoding="utf8") as manifest:
            manifest.write('\n[native]\nsource="wait.h"\n')
        app.write_text(APP.replace("void main()", 'extern "C" void waitForCancel();\n'
                                    'public void pauseCase() { unsafe { waitForCancel(); } }\nvoid main()'),
                       encoding="utf8")
        source.write_text('module probe_test;\nimport probe { pauseCase };\n'
                          'public bool test_wait() { pauseCase(); return true; }\n', encoding="utf8")
        with subprocess.Popen([exe, "test", "--json", "--cancel-stdin", "--module", "probe_test"],
                              cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, encoding="utf8") as child:
            line = child.stderr.readline()
            out, log = child.communicate("cancel\n", timeout=15)
            assert line.strip() == "ready", (line, log)
            rows = [json.loads(row) for row in out.splitlines()]
            assert child.returncode == 1 and rows[-1]["status"] == "cancelled", (rows, log)
            assert [r["status"] for r in rows if r["event"] == "result"] == ["cancelled"], rows
        source.write_text(TEST, encoding="utf8")
        events("--test", "probe_test::test_one")
        for path, old in saved.items():
            assert path.read_bytes() == old, path
        assert "WRONG MAIN" in invoke("run").stdout
    print("PASS Test Explorer discovery, overlays, selection, outcomes, cancellation, DAP and application preservation")


if __name__ == "__main__":
    main()
