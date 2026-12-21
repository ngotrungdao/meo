#!/usr/bin/env python3
"""Exercise console input, output, error handling, and allocation cleanup."""

import argparse
import json
import os
from pathlib import Path
import queue
import subprocess
import tempfile
import threading

from test_support import run_command, sweep_io_allocations as sweep


FIXTURES = Path(__file__).resolve().parent
ROOT = FIXTURES.parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    programs = json.loads((FIXTURES / "console_input_cases.json").read_text(encoding="utf-8"))
    newline = os.linesep.encode()
    with tempfile.TemporaryDirectory(prefix="vo4-console-tests-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, generated = app / "main.vo4", root / "program.c"
        build_number = 0

        def require(command, message):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{message} ({status}): {text}")
            return text

        def build(text):
            nonlocal build_number
            build_number += 1
            exe = root / f"program-{build_number}.exe"
            source.write_text(text, encoding="utf-8")
            require([compiler, "--emit-c", source, generated], "Console input compilation failed")
            require([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-o", exe, generated],
                    "Console input program build failed")
            return exe

        def build_probe(source_name="allocation_probe.c"):
            exe = root / f"{Path(source_name).stem}-{build_number}.exe"
            require([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-DVO4_COUNT_ATTEMPTS",
                     "-I", root, "-o", exe, FIXTURES / source_name],
                    "Console allocation probe build failed")
            return exe

        def run(exe, data=b"", arguments=()):
            return subprocess.run([str(exe), *map(str, arguments)], cwd=root, input=data,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)

        def check(exe, data, expected, message):
            result = run(exe, data)
            if result.returncode or result.stdout != expected:
                raise RuntimeError(f"{message} ({result.returncode}): {result.stdout!r} {result.stderr!r}")

        def interactive(exe, prompt, result_stream, expected_out, expected_err):
            child = subprocess.Popen([str(exe)], cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE)
            stream = child.stdout if result_stream == "stdout" else child.stderr
            received = queue.Queue()

            def read_prompt():
                try:
                    received.put((stream.read(len(prompt)), None))
                except OSError as error:
                    received.put((None, error))

            reader = threading.Thread(target=read_prompt, daemon=True)
            reader.start()
            try:
                try:
                    actual, error = received.get(timeout=5)
                except queue.Empty:
                    raise RuntimeError("Console prompt was not flushed before waiting for input")
                if error:
                    raise RuntimeError(f"Could not read console prompt: {error}")
                if actual != prompt:
                    raise RuntimeError(f"Unexpected console prompt: {actual!r}")
                stdout, stderr = child.communicate("H\u00e9 \U0001f600\n".encode("utf-8"), timeout=5)
                if child.returncode or stdout != expected_out or stderr != expected_err:
                    raise RuntimeError(f"Console prompt output failed: {stdout!r} {stderr!r}")
            finally:
                if child.poll() is None:
                    child.kill()
                    child.wait()
                reader.join()
                for stream in (child.stdin, child.stdout, child.stderr):
                    if stream and not stream.closed:
                        stream.close()

        exe = build(programs["basicCallables"])
        runtime = generated.read_bytes()
        if b"vo_child_new(" in runtime or b"vo_child_stream_start(" in runtime:
            raise RuntimeError("Basic process calls emitted child process support")
        for data, prefix in ((b"", b"EOF"), (b"\r\n", b""), (b"a\xff\n", b"encoding1" + newline),
                             ("Hé 😀\n".encode(), "Hé 😀".encode())):
            result = run(exe, data, ["argument"])
            expected = prefix + b"1" + newline + b"null" + newline
            if (result.returncode, result.stdout, result.stderr) != (7, expected, b"argumentexitCode"):
                raise RuntimeError(f"Console/process callable behavior changed: {result!r}")
        probe = build_probe()
        suffix = b"2" + newline + b"null" + newline
        sweep(probe, b"abc\n", b"abc" + suffix, "Callable input and status", 7, b"{index}exitCode")
        sweep(probe, b"a\xff\n", b"encoding1" + newline + suffix,
              "Callable encoding error and status", 7, b"{index}exitCode")

        exe = build((FIXTURES / "standard_callables.vo4").read_text(encoding="utf-8"))
        for data, output in ((b"\n", b"|EOF"), (b"\xff\nnext\n", b"encoding|next"),
                             ("Hé\n😀".encode(), "Hé|😀".encode())):
            result = run(exe, data, ["argument", "second"])
            if (result.returncode, result.stdout, result.stderr) != (2, output, b"argumentexitCode"):
                raise RuntimeError(f"Stored or forwarded function reference failed: {result!r}")
        probe = build_probe()
        sweep(probe, b"first\nsecond", b"first|second", "Forwarded callable", 2, b"{index}exitCode")
        sweep(probe, b"\xff\nnext\n", b"encoding|next", "Forwarded recovery", 2, b"{index}exitCode")

        # Generic printing owns formatting temporaries even when the input is absent.
        build((FIXTURES / "console_print.vo4").read_text(encoding="utf-8"))
        cases = json.loads((ROOT / "tests/harness/runtime_cases.json").read_text(encoding="utf-8"))
        output = next(case["Output"] for case in cases if case["Name"] == "console_print")
        sweep(build_probe(), b"", output.encode().replace(b"\n", newline) + newline, "Generic print")

        def reject_reference(signature, expression, error, invocation=""):
            source.write_text("module app; import std.console as io; import builtin.process as cli; "
                              f"alias Test = {signature}; void main() {{ Test v_ref = {expression}; {invocation} }}")
            status, text = run_command([compiler, "--emit-c", source, generated], root)
            if status != 1 or error not in text:
                raise RuntimeError(f"Expected {error} for {expression}: {status} {text}")

        for signature, target in (("string Function()", "io.readLine"),
                                  ("void Function(string?)", "io.write"),
                                  ("void Function()", "io.writeError"),
                                  ("int64? Function()", "cli.argumentCount"),
                                  ("string Function(int64)", "cli.argumentAt"),
                                  ("void Function(uint32)", "cli.setExitCode")):
            reject_reference(signature, target, "does not match callable 'Test'")
        for signature, target in (("string? Function()", "io._readLine"),
                                  ("void Function(string, bool)", "io._write"),
                                  ("int64 Function()", "cli._argumentCount"),
                                  ("string? Function(int64)", "cli._argumentAt"),
                                  ("void Function(uint32)", "cli._setExitCode")):
            reject_reference(signature, target, "private to module")
        reject_reference("void Function(string)", "io.write", "callable arguments do not have names",
                         'v_ref(v_text = "bad");')
        print("PASS standard callable signature, privacy and argument diagnostics", flush=True)

        build(programs["callableTrace"])
        probe = build_probe()
        for data, exception, function, call in ((b"\xff", "ConsoleError", "readLine", "v_read()"),
                                                 (b"", "ProcessError", "setExitCode", "v_set(-1)")):
            result = run(probe, data)
            line = next(i for i, text in enumerate(programs["callableTrace"].splitlines(), 1) if call in text)
            frames = result.stderr.decode(errors="replace").splitlines()
            if (result.returncode != 1 or result.stdout or len(frames) != 3 or
                    f"uncaught exception '{exception}'" not in frames[0] or
                    f"at {function} (" not in frames[1] or "api.vo4:" not in frames[1] or
                    "at main (" not in frames[2] or not frames[2].endswith(f"main.vo4:{line})")):
                raise RuntimeError(f"Callable exception trace or cleanup changed: {result!r}")
        print("PASS callable exception types, provider frames and caller locations", flush=True)

        exe = build(programs["lines"])
        cases = (
            (b"one\r\n\r\nh\xc3\xa9llo", b"LINE:3:3|LINE:0:0|LINE:6:5|EOF|EOF|"),
            (b"", b"EOF|EOF|EOF|EOF|EOF|"),
            (b"a\x1ab\n", b"LINE:3:3|EOF|EOF|EOF|EOF|"),
        )
        for data, expected in cases:
            check(exe, data, expected.replace(b"|", b"|" + newline), "Console input case failed")
        expected = b"LINE:8192:8192|EOF|EOF|EOF|EOF|".replace(b"|", b"|" + newline)
        check(exe, b"x" * 8192, expected, "Long console line failed")
        sweep(build_probe(), b"x" * 8192, expected, "Console allocation failure")

        build(programs["encodingError"])
        result = run(build_probe(), b"a\xff")
        if (result.returncode or result.stdout != b"ERROR:encoding:1|" + newline or
                b"live allocation at exit" in result.stderr or b"allocation accounting mismatch" in result.stderr):
            raise RuntimeError(f"Invalid UTF-8 was not reported with its byte offset: {result.stdout!r} {result.stderr!r}")

        exe = build(programs["recover"])
        prefix = "é😀".encode()
        for bad in (b"\xff", b"\xc0\x80", b"\xed\xa0\x80", b"\xf4\x90\x80\x80", b"\xf0\x9f"):
            check(exe, prefix + bad + b"\r\nok\n", b"encoding:0:6|ok|EOF", "Invalid line recovery")
        check(exe, prefix + b"\xe2\x82", b"encoding:0:6|EOF|EOF", "Truncated UTF-8 at EOF")
        sweep(build_probe(), prefix + b"\xff\nok\n", b"encoding:0:6|ok|EOF",
              "Console encoding exception recovery")

        exe = build(programs["prompt"])
        interactive(exe, b"Your name: ", "stdout", "Hello, H\u00e9 \U0001f600!".encode("utf-8"), b"")
        name = b"a" * 64
        sweep(build_probe(), name + b"\n", b"Your name: Hello, " + name + b"!",
              "Console prompt allocation failure")

        exe = build(programs["errorPrompt"])
        interactive(exe, b"Error prompt: ", "stderr", b"stdout" + newline,
                    "Error: H\u00e9 \U0001f600".encode("utf-8"))
        exe = build(programs["echo"])
        for data, expected in ((b"\r", b"\r"), (b"a\rb\r\n", b"a\rb"), (b"\r\r\n", b"\r"),
                               (b"\x1a", b"\x1a"), ("😀末".encode(), "😀末".encode())):
            check(exe, data, expected, "Redirected line ending or partial EOF")
        check(exe, b"a\x00b\n", b"a\x00b", "Console write did not preserve an embedded NUL")
        payload = b"a\x00b" * 2048
        sweep(build_probe(), payload + b"\n", payload, "Console read/write handoff")
        exe = build(programs["parseInput"])
        for data, expected in ((b"1\x002\n", b"-1"), (b"-42\n", b"-42"),
                               (b"9223372036854775808\n", b"-1")):
            check(exe, data, expected + newline, "Console integer parsing failed")

        exe = build((ROOT / "examples" / "78_console_input" / "app" / "main.vo4").read_text(encoding="utf-8"))
        examples = (
            (b"  +42  \n", b"Enter an integer: You entered: 42" + newline),
            (b"invalid\n9223372036854775808\n-8\n",
             b"Enter an integer: Please enter a valid int64." + newline +
             b"Enter an integer: Please enter a valid int64." + newline + b"Enter an integer: You entered: -8" + newline),
            (b"", b"Enter an integer: End of input." + newline),
            (b"\n", b"Enter an integer: Please enter a valid int64." + newline + b"Enter an integer: End of input." + newline),
            (b"\xff\n", b"Enter an integer: Console error: encoding (code 0)" + newline),
        )
        for data, expected in examples:
            check(exe, data, expected, "Console example failed")
        require([compiler, source], "Console example direct build failed")
        for data, expected in examples:
            check(app / "main.exe", data, expected, "Directly compiled console example failed")
        sweep(build_probe(), b"invalid\n 42 \n",
              b"Enter an integer: Please enter a valid int64." + newline + b"Enter an integer: You entered: 42" + newline,
              "Console example allocation failure")

        build(programs["writeFailure"])
        result = run(build_probe("console_write_probe.c"))
        if result.returncode:
            raise RuntimeError(f"Console write error probe failed: {result.stderr!r}")

        sweep(build_probe("console_boundary_probe.c"), b"", b"", "Windows console boundary probe", stderr=b"visible")
        print("PASS terminal Unicode boundaries, error recovery, short writes and flush failures", flush=True)

        build(programs["terminal"])
        terminal_app, terminal_probe = root / "terminal-app.exe", root / "terminal-probe.exe"
        require([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", terminal_app,
                 FIXTURES / "console_terminal_app.c"], "Windows pseudo-console program build failed")
        require([cc, "-std=c99", "-o", terminal_probe, FIXTURES / "console_terminal_probe.c"],
                "Windows pseudo-console probe build failed")
        result = run(terminal_probe, arguments=[terminal_app])
        if result.returncode == 77:
            print("SKIP Windows pseudo-console tests: API unavailable", flush=True)
        elif result.returncode:
            raise RuntimeError(f"Windows pseudo-console input and output test failed: {result.stderr!r}")
        else:
            result = run(terminal_probe, arguments=[terminal_app, "partial"])
            if result.returncode:
                raise RuntimeError(f"Windows pseudo-console partial line at EOF test failed: {result.stderr!r}")
        print("PASS console line input, prompt flushing, Unicode, errors, and cleanup", flush=True)


if __name__ == "__main__":
    main()
