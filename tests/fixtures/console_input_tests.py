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

from test_support import run_command


FIXTURES = Path(__file__).resolve().parent
ROOT = FIXTURES.parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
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
            require([tcc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-o", exe, generated],
                    "Console input program build failed")
            return exe

        def build_probe(source_name="allocation_probe.c"):
            exe = root / f"allocation-probe-{build_number}.exe"
            require([tcc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", exe, FIXTURES / source_name],
                    "Console allocation probe build failed")
            return exe

        def run(exe, data=b"", arguments=()):
            return subprocess.run([str(exe), *map(str, arguments)], cwd=root, input=data,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)

        def check(exe, data, expected, message):
            result = run(exe, data)
            if result.returncode or result.stdout != expected:
                raise RuntimeError(f"{message} ({result.returncode}): {result.stdout!r} {result.stderr!r}")

        def sweep(exe, data, expected, limit, message, require_failures=False):
            for failure in range(1, limit + 1):
                result = run(exe, data, [failure])
                if result.returncode == 0 and result.stdout == expected:
                    if require_failures and failure == 1:
                        raise RuntimeError(f"{message} did not exercise an allocation failure")
                    return
                if (result.returncode != 1 or b"VO4 string allocation failed" not in result.stderr or
                        b"live allocation at exit" in result.stderr or
                        b"allocation accounting mismatch" in result.stderr):
                    raise RuntimeError(f"{message} {failure} was not cleaned up: {result.stdout!r} {result.stderr!r}")
            raise RuntimeError(f"{message} exceeded its limit")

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
        sweep(build_probe(), b"x" * 8192, expected, 16, "Console allocation failure")

        build(programs["encodingError"])
        result = run(build_probe(), b"a\xff")
        if (result.returncode or result.stdout != b"ERROR:encoding:1|" + newline or
                b"live allocation at exit" in result.stderr or b"allocation accounting mismatch" in result.stderr):
            raise RuntimeError(f"Invalid UTF-8 was not reported with its byte offset: {result.stdout!r} {result.stderr!r}")

        exe = build(programs["prompt"])
        interactive(exe, b"Your name: ", "stdout", "Hello, H\u00e9 \U0001f600!".encode("utf-8"), b"")
        name = b"a" * 64
        sweep(build_probe(), name + b"\n", b"Your name: Hello, " + name + b"!", 16,
              "Console prompt allocation failure")

        exe = build(programs["errorPrompt"])
        interactive(exe, b"Error prompt: ", "stderr", b"stdout" + newline,
                    "Error: H\u00e9 \U0001f600".encode("utf-8"))
        exe = build(programs["echo"])
        check(exe, b"a\x00b\n", b"a\x00b", "Console write did not preserve an embedded NUL")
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
              32, "Console example allocation failure", require_failures=True)

        build(programs["writeFailure"])
        result = run(build_probe("console_write_probe.c"))
        if result.returncode:
            raise RuntimeError(f"Console write error probe failed: {result.stderr!r}")

        build(programs["terminal"])
        terminal_app, terminal_probe = root / "terminal-app.exe", root / "terminal-probe.exe"
        require([tcc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", terminal_app,
                 FIXTURES / "console_terminal_app.c"], "Windows pseudo-console program build failed")
        require([tcc, "-std=c99", "-o", terminal_probe, FIXTURES / "console_terminal_probe.c"],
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
