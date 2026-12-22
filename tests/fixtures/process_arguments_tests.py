#!/usr/bin/env python3
"""Exercise process arguments, child processes, streams, and cleanup."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from test_support import build_windows_coff_archive, find_archiver, run_command, sweep_io_allocations


FIXTURES = Path(__file__).resolve().parent
ROOT = FIXTURES.parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    ar = find_archiver(cc) if os.name != "nt" else None
    data = json.loads((FIXTURES / "process_arguments_cases.json").read_text(encoding="utf-8"))
    newline = os.linesep
    with tempfile.TemporaryDirectory(prefix="vo4-process-tests-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, generated = app / "main.vo4", root / "program.c"

        def require(command, message):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{message} ({status}): {text}")

        def build_source(text):
            source.write_text(text, encoding="utf-8")
            require([compiler, "--emit-c", source, generated], "Process test compilation failed")

        def build_probe(name, filename, flags=()):
            exe = root / (name + ".exe")
            require([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", *flags, "-I", root, "-o", exe,
                     FIXTURES / filename], f"{name} build failed")
            return exe

        def run(exe, arguments=(), raw=None, env=None):
            if raw is not None:
                command = subprocess.list2cmdline([str(exe)]) + " " + raw
            else:
                command = [str(exe), *map(str, arguments)]
            result = subprocess.run(command, cwd=root, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE, timeout=60)
            return result.returncode, result.stdout.decode("utf-8"), result.stderr.decode("utf-8")

        def check(exe, arguments=(), output="", error="", status=0, raw=None, env=None):
            actual = run(exe, arguments, raw, env)
            expected = (status, output.replace("\n", newline), error.replace("\n", newline))
            if actual != expected:
                raise RuntimeError(f"Unexpected result for {exe} {arguments!r} ({raw!r}): {actual!r}; expected {expected!r}")

        def failure_sweep(exe, arguments, expected, limit, error_pattern, leak_pattern, label,
                          baseline=False):
            measured = limit is None
            if measured:
                status, output, error = run(exe, arguments("count"))
                report = re.fullmatch(r"allocation attempts (\d+)\r?\n", error)
                if status or output != expected.replace("\n", newline) or not report or not int(report[1]):
                    raise RuntimeError(f"{label} invalid baseline: {status} {output!r} {error!r}")
                limit = int(report[1])
            elif baseline:
                check(exe, arguments(0), expected)
            for failure in range(1, limit + 1):
                status, output, error = run(exe, arguments(failure))
                # Readiness timing changes how many stream operations are needed.
                # Only accept a shorter run when the probe proves no fault fired.
                if measured and status == 0 and output == expected.replace("\n", newline):
                    report = re.fullmatch(r"allocation attempts (\d+)\r?\n", error)
                    if report and 0 < int(report[1]) < failure:
                        return failure - 1
                if not measured and status == 0 and output == expected.replace("\n", newline) and not error:
                    if failure == 1:
                        raise RuntimeError(f"{label} did not exercise an allocation failure")
                    return failure - 1
                if status != 1 or not re.search(error_pattern, error) or re.search(leak_pattern, error):
                    raise RuntimeError(f"{label} {failure} was not cleaned up: {status} {output!r} {error!r}")
            if measured:
                return limit
            raise RuntimeError(f"{label} exceeded its limit")

        build_source(data["programs"]["scheduled"])
        scheduled = root / "scheduled.exe"
        require([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-o", scheduled, generated],
                "Scheduled process test build failed")
        check(scheduled, ["two words", "café😀"], "café😀\ntwo words\n", status=2)
        check(scheduled, [], "absent\nmissing\n")
        print("PASS scheduled process arguments and exit status", flush=True)

        build_source(data["programs"]["arguments"])
        program = root / "program.exe"
        require([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-o", program, generated], "Process test build failed")
        prefix = "count:0\ntrue\ntrue\ntrue\n"
        check(program, output=prefix)
        unicode = "\u00e9\U0001f642"
        check(program, raw='"alpha" "" "two words" "' + unicode + '" "tail\\\\\\"quote"',
              output=f'count:5\ntrue\ntrue\ntrue\narg:alpha\narg:\narg:two words\narg:{unicode}\narg:tail\\"quote\n')
        check(program, raw='"first" "\ud800"',
              output="count:2\ntrue\ntrue\ntrue\narg:first\nerror:encoding:1113\n")
        error_probe = build_probe("error-probe", "allocation_probe.c")
        check(error_probe, raw='0 "first" "\ud800"',
              output="count:3\ntrue\ntrue\ntrue\narg:0\narg:first\nerror:encoding:1113\n")
        for mode in (1, 2):
            probe = build_probe(f"system-error-{mode}", "process_error_probe.c", [f"-DPROCESS_FAILURE={mode}"])
            check(probe, output="error:arguments:5\n")

        source.write_text(data["programs"]["bad_type"], encoding="utf-8")
        status, output, error = run(compiler, ["--emit-c", source, generated])
        if status == 0 or "expected int64" not in error:
            raise RuntimeError(f"Process argument type was not rejected: {output} {error}")
        source.write_text((ROOT / "examples" / "79_process_arguments" / "app" / "main.vo4").read_text(encoding="utf-8"), encoding="utf-8")
        require([compiler, source], "Process example build failed")
        example = app / "main.exe"
        check(example, output="No arguments.\n")
        check(example, ["hello", "two words"], "Argument 0: hello\nArgument 1: two words\n")

        header, provider = root / "api.h", root / "api.c"
        obj, archive = root / "api.o", root / "api.a"
        header.write_text("#include <stdint.h>\nint64_t answer(void);\n", encoding="utf-8")
        provider.write_text("#include <stdint.h>\nint64_t answer(void) { return 42; }\n", encoding="utf-8")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            require([cc, "-std=c99", "-c", "-o", obj, provider], "Process native provider build failed")
            require([ar, "rcs", archive, obj], "Process native provider archive failed")
        native_app = root / "native" / "app"
        native_app.mkdir(parents=True)
        native_source = native_app / "main.vo4"
        native_source.write_text(data["programs"]["native"], encoding="utf-8")
        require([compiler, "--c-header", header, "--native-lib", archive, native_source], "Process native build failed")
        check(native_app / "main.exe", ["hello"], "1\n42\n")

        build_source(data["programs"]["allocation"])
        probe = build_probe("allocation", "allocation_probe.c",
                            ["-DVO4_COUNT_ATTEMPTS", "-DPROCESS_ARGUMENT_PROBE"])
        sweep_io_allocations(probe, b"", b"true\r\n", "Process argument copy and print")
        # Exercise the package adapter directly as well as through its Vo4 owner.
        build_source(data["programs"]["import"])
        command = build_probe("command-line-probe", "process_commandline_probe.c")
        check(command, output="PASS Windows child argument quoting and cleanup\n")
        status, output, error = run(command, ["allocation"])
        if status != 1 or "VO4 string allocation failed" not in error or "command line allocation leaked" in error:
            raise RuntimeError(f"Process command-line allocation failure was not cleaned up: {status} {output} {error}")

        child = build_probe("child-probe", "process_child_probe.c")
        count = failure_sweep(child, lambda n: [n], "PASS owned child startup and cleanup\n", 48,
                              r"VO4 (object|string) allocation failed",
                              r"child (allocation|handle) leaked|untracked or double free",
                              "Owned child failure", baseline=True)
        print(f"PASS owned child lifecycle ({count} allocation failures)", flush=True)
        unicode_dir = root / "lookup space \u00e9"
        unicode_dir.mkdir()
        unicode_child = unicode_dir / "child-probe.exe"
        shutil.copyfile(child, unicode_child)
        check(unicode_child, [0], "PASS owned child startup and cleanup\n")
        for fault in range(1, 6):
            check(child, [f"lookup-fault-{fault}"], "PASS child lookup failure cleanup\n")
        for mode, error in (
            ("slow-exit", "VO4 child cleanup: termination wait failed (code 1460)\n"),
            ("terminate-failure", "VO4 child cleanup: termination failed (code 5)\n"),
            ("terminate-other-failure", "VO4 child cleanup: termination failed (code 6)\n"),
            ("close-failure", "VO4 child cleanup: thread close failed (code 6)\n"),
        ):
            check(child, [mode], "PASS owned child cleanup failure reporting\n", error)
        print("PASS owned child cleanup failure reporting", flush=True)
        check(child, ["exit-race"], "PASS child exit race cleanup\n")
        print("PASS child exit race cleanup", flush=True)
        check(child, ["exit-race-wait-failure"], "PASS child exit race cleanup\n",
              "VO4 child cleanup: exit confirmation wait failed (code 6)\nVO4 child cleanup: termination failed (code 5)\n")
        check(child, ["exit-race-stress"], "PASS child exit race stress\n")
        print("PASS child exit race stress and confirmation failure reporting", flush=True)

        pipe = build_probe("pipe-probe", "process_pipe_probe.c")
        check(pipe, ["stream"], "PASS child streaming and cleanup\n")
        print("PASS child streaming and cleanup", flush=True)
        check(pipe, [0], "PASS owned overlapped pipe pairs\n")
        status, output, error = run(pipe, [1])
        if status != 1 or "VO4 string allocation failed" not in error or re.search(r"pipe (allocation|handle|library) leaked", error):
            raise RuntimeError(f"Pipe allocation failure was not cleaned up: {status} {output} {error}")
        for fault in range(2, 13):
            check(pipe, [fault], "PASS pipe failure cleanup\n")
        print("PASS owned pipe creation and failure cleanup", flush=True)
        check(pipe, ["pipe-close-failure"], "PASS owned overlapped pipe pairs\n",
              "VO4 child cleanup: pipe close failed (code 6)\n")
        for fault in (*range(13, 23), 26):
            check(pipe, [fault], "PASS redirected child failure cleanup\n")
        count = failure_sweep(pipe, lambda n: [f"alloc-{n}"], "PASS owned overlapped pipe pairs\n", 32,
                              r"VO4 (object|string) allocation failed",
                              r"pipe (allocation|handle|library|security descriptor) leaked",
                              "Redirected child allocation failure")
        print(f"PASS redirected child failure cleanup ({count} allocation failures)", flush=True)

        source.write_text((ROOT / "examples" / "89_process_streams" / "app" / "main.vo4").read_text(encoding="utf-8"), encoding="utf-8")
        require([compiler, source], "Streaming example build failed")
        expected = sorted(("stdout byte: 65", "stdout byte: 0", "stdout byte: 255", "stderr byte: 33", "exit: 7"))

        def check_stream(arguments, env=None):
            status, output, error = run(example, arguments, env=env)
            if status or sorted(output.rstrip("\r\n").splitlines()) != expected or error:
                raise RuntimeError(f"Streaming example failed: {status} {output} {error}")

        check_stream([pipe, "stream-emit"])
        utf8_app = root / "utf8" / "app"
        utf8_app.mkdir(parents=True)
        utf8_source = utf8_app / "main.vo4"
        utf8_source.write_text((ROOT / "examples" / "90_process_utf8" / "app" / "main.vo4").read_text(encoding="utf-8"), encoding="utf-8")
        require([compiler, utf8_source], "UTF-8 streaming example build failed")
        utf8 = utf8_app / "main.exe"
        check(utf8, [pipe, "stream-text"], "\u20ac", "\U0001f642\nexit: 0\n")
        for mode, offset in (("stream-invalid-text", 2), ("stream-truncated-text", 0)):
            check(utf8, [pipe, mode], error=f"UTF-8 error: utf8:{offset}\n", status=1)
        env = os.environ.copy()
        env["PATH"] = str(root)
        check_stream(["pipe-probe", "stream-emit"], env)

        build_source((FIXTURES / "process_streams.vo4").read_text(encoding="utf-8"))
        stream = build_probe("stream-probe", "process_pipe_probe.c")
        count = failure_sweep(stream, lambda n: [f"run-generated-{n}", pipe], "true\n" * 9, None,
                              r"VO4 ((object|string|native buffer|embedded list|exception storage).*failed|weak handle acquisition failed)",
                              r"pipe (allocation|handle|library|security descriptor|arguments) leaked|untracked",
                              "Public streaming failure")
        print(f"PASS public streaming example and cleanup ({count} allocation failures)", flush=True)
        for code, expected_error in data["rejections"]:
            source.write_text("module app; import std.process as process; " + code, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            status, output, error = run(compiler, ["--emit-c", source, generated])
            if status == 0 or expected_error not in error or generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected streaming ownership/type rejection {expected_error!r}: {output} {error}")
        build_source(data["programs"]["stream_fault"])
        stream = build_probe("stream-probe", "process_pipe_probe.c")
        for fault in (*range(2, 21), 23, 24, 25):
            status, output, error = run(stream, [f"run-generated-fault-{fault}", pipe])
            if status or not re.fullmatch(r"[A-Za-z]+\r\ntrue\r\n", output) or error:
                raise RuntimeError(f"Public streaming system failure {fault} was not reported and cleaned up: {status} {output} {error}")
        build_source(data["programs"]["import"])
        print("PASS process arguments, Unicode and example", flush=True)


if __name__ == "__main__":
    main()
