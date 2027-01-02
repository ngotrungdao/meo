#!/usr/bin/env python3
"""Exercise console input, output, error handling, and allocation cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import json
import os
import queue
import subprocess
import tempfile
import threading

from tests.stdlib.packages.package_independence_tests import copy_provider, package, patch_file, run as package_run
from tests.support.test_support import run_command, sweep_io_allocations as sweep


FIXTURES = TESTS
ROOT = FIXTURES.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    args = parser.parse_args()
    flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.asan else []
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    programs = json.loads((FIXTURES / "stdlib/process/console_input_cases.json").read_text(encoding="utf-8"))
    newline = os.linesep.encode()
    with tempfile.TemporaryDirectory(prefix="meo-console-tests-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, generated = app / "main.meo", root / "program.c"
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
            require([cc, "-std=c99", *flags, "-DMEO_RUNTIME_VALIDATE", "-o", exe, generated],
                    "Console input program build failed")
            return exe

        def build_probe(source_name="allocation_probe.c"):
            exe = root / f"{Path(source_name).stem}-{build_number}.exe"
            require([cc, "-std=c99", *flags, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-DPROCESS_ARGUMENT_PROBE",
                     "-I", root, "-o", exe, input_path(source_name)],
                    "Console allocation probe build failed")
            return exe

        def run(exe, data=b"", arguments=()):
            return subprocess.run([str(exe), *map(str, arguments)], cwd=root, input=data,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)

        def check(exe, data, expected, message):
            result = run(exe, data)
            if result.returncode or result.stdout != expected or result.stderr:
                raise RuntimeError(f"{message} ({result.returncode}): {result.stdout!r} {result.stderr!r}")

        def interactive(exe, prompt, result_stream, expected_out, expected_err, prefix=b""):
            child = subprocess.Popen([str(exe)], cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE)
            if prefix:
                child.stdin.write(prefix)
                child.stdin.flush()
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

        # Replace only the renamed package's reader. No real OS should
        # produce these replies, and no invalid reply may publish a line.
        local = root / "myconsole"
        copy_provider(compiler.parent / "stdlib/console", local, '[native]\nsource="native/console.h"\n')
        project = package(root, "client", """
            import myconsole as io;
            void main() {
                int64 iValue = 0;
                while (iValue < 8) {
                    string lineValue = "old";
                    try { io.LineResult result = io.readLine(); if (result.available) { lineValue = result.value; } else { lineValue = "eof"; } }
                    catch (io.ConsoleError errorValue) {
                        io.write(`${errorValue.operationValue}:${errorValue.codeValue}:${errorValue.offsetValue}:`);
                    }
                    io.write(lineValue + "|");
                    iValue = iValue + 1;
                }
            }
        """, ["myconsole"], "application")
        package_run(project, compiler, "update")
        header = local / "native/console.h"
        scripted = header.read_text().replace("int64_t used = start;", """
            static int step;
            state[0] = MEO_LINE_COMPLETE;
            switch (step++) {
                case 0: return size + 1;
                case 1: state[0] = 99; return 0;
                case 2: state[0] = MEO_LINE_MORE; return 0;
                case 3: state[1] = 2; return 0;
                case 4: return INT64_MIN;
                case 5: return -17;
                case 6: bytes[0] = 255; return 1;
                default: bytes[0] = 'A'; return 1;
            }
            int64_t used = start;
        """)
        with patch_file(header, scripted):
            client = package_run(project, compiler, "build", "--locked")
            package_run(project, client, expected="read:0:-1:old|" * 5 +
                        "read:17:-1:old|encoding:0:0:old|A|")
        print("PASS invalid console replies, error translation and recovery", flush=True)

        output_probe = root / "output-probe.exe"
        require([cc, "-std=c99", *flags, "-I", compiler.parent / "stdlib/console/native",
                 FIXTURES / "stdlib/process/providers/console_output_probe.c", "-o", output_probe], "Output probe build failed")
        require([output_probe], "Unexpected short write, retry or flush behavior")
        print("PASS direct short writes and initial flush failures without replay", flush=True)

        native = root / "native-console.exe"
        require([cc, "-std=c99", *flags, "-I", compiler.parent / "stdlib/console/native",
                 FIXTURES / "interop/providers/native/console_native_probe.c", "-o", native], "Standalone console build failed")
        result = run(native, b"a\0b\n")
        if (result.returncode, result.stdout, result.stderr) != (0, b"a\0b", b"err"):
            raise RuntimeError(f"Native console round trip failed: {result!r}")
        print("PASS standalone native console without the Meo runtime", flush=True)

        build("""
            module app; import std.console as io;
            void main() {
                try { io.writeAsync("unexpected"); }
                catch (io.ConsoleError errorValue) { io.write(errorValue.operationValue); }
                int64 iValue = 0;
                while (iValue < 64) {
                    io.LineResult result = io.readLineAsync();
                    if (result.available) { io.writeAsync(result.value); } else { io.writeAsync("EOF"); }
                    io.writeErrorAsync(".");
                    iValue = iValue + 1;
                }
            }
        """)
        result = run(build_probe("console_pool_probe.c"), b"x\n" * 64)
        if (result.returncode, result.stdout, result.stderr) != (0, b"write" + b"x" * 64, b"." * 64):
            raise RuntimeError(f"Console worker reuse failed: {result!r}")
        print("PASS console startup failure, one worker for 192 calls and shutdown", flush=True)

        exe = build((FIXTURES / "stdlib/process/runtime/console_async.meo").read_text())
        interactive(exe, b"ready>", "stdout", "Hé 😀".encode() + newline, b"done")
        # Redirected input can complete before the prompt task runs.
        for data, expected in ((b"", b"EOF"), (b"\r\n", b""), (b"a\0b\n", b"a\0b"),
                               (b"x" * 4095 + b"\r\n", b"x" * 4095),
                               (b"x" * 4095 + "😀".encode(), b"x" * 4095 + "😀".encode()),
                               (b"x" * 8191 + b"\r", b"x" * 8191 + b"\r")):
            result = run(exe, data)
            if (result.returncode, result.stdout, result.stderr) != (0, b"ready>" + expected + newline, b"done"):
                raise RuntimeError(f"Async console round trip failed: {result!r}")
        exe = build("""
            module app; import std.console as io;
            void readOne() {
                try { io.LineResult result = io.readLineAsync();
                    if (result.available) { io.writeAsync(result.value); } else { io.writeAsync("EOF"); } }
                catch (io.ConsoleError errorValue) { io.writeAsync(errorValue.operationValue); }
            }
            void main() {
                own Task<void> readerOwner = async { readOne(); };
                readOne();
                await readerOwner;
            }
        """)
        interactive(exe, b"busy", "stdout", "Hé 😀".encode(), b"")
        # Keep stdin open and never drain stdout until the program exits.
        cancel = (FIXTURES / "stdlib/process/runtime/console_cancel.meo").read_text()
        def blocked(exe, data, expected, expected_error=b""):
            with subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE) as child:
                try:
                    if data:
                        child.stdin.write(data)
                        child.stdin.flush()
                    child.wait(timeout=5)
                finally:
                    if child.poll() is None:
                        child.kill()
                        child.wait()
                output, error = child.stdout.read(), child.stderr.read()
                if child.returncode or error != expected_error or (expected is not None and output != expected):
                    raise RuntimeError(f"Blocked shutdown: {child.returncode} {output[:40]!r} {error!r}")
                if expected is None and (not output or output.strip(b"x")):
                    raise RuntimeError("Expected a partial write before cancellation")

        exe = build(cancel)
        blocked(exe, b"", b"cancelled")
        blocked(exe, b"unfinished", b"cancelled")
        blocked(build((FIXTURES / "stdlib/process/runtime/console_cancel_write.meo").read_text()), b"", None, b"busy")
        for method in ("readLine", "readLineAsync"):
            exe = build(cancel.replace("    yield();", f'    yield(); io.LineResult nextLine = io.{method}(); if (nextLine.available) {{ io.write(nextLine.value); }} else {{ io.write("EOF"); }}'))
            interactive(exe, b"cancelled", "stdout", "Hé 😀".encode(), b"", b"")
            interactive(exe, b"cancelled", "stdout", "prefixHé 😀".encode(), b"", b"prefix")
        print("PASS blocked input/output shutdown and cancelled input recovery", flush=True)
        build("""
            module app; import std.console as io;
            void main() {
                try { io.write("hidden"); }
                catch (io.ConsoleError e) { io.writeError(`${e.offsetValue}|`); }
                try { io.write("visible"); }
                catch (io.ConsoleError flush) { io.writeError(`${flush.offsetValue}|`); }
                try { io.writeAsync("abcd"); }
                catch (io.ConsoleError workerValue) { io.writeError(`${workerValue.offsetValue}`); }
            }
        """)
        result = run(build_probe("console_progress_probe.c"))
        expected = b"0|3|2"
        if (result.returncode, result.stdout, result.stderr) != (0, b"", expected):
            raise RuntimeError(f"Console progress or replay failed: {result!r}")
        print("PASS preflight, direct sync and partial worker progress", flush=True)
        for method in ("write", "writeAsync"):
            exe = build((FIXTURES / "stdlib/process/runtime/console_pipe_error.meo").read_text().replace("io.writeAsync(", f"io.{method}("))
            read_fd, write_fd = os.pipe()
            os.close(read_fd)
            with os.fdopen(write_fd, "wb") as closed_pipe:
                result = subprocess.run([exe], stdout=closed_pipe, stderr=subprocess.PIPE, timeout=10)
            if result.returncode or result.stderr != b"write:0":
                raise RuntimeError(f"Broken output pipe failed: {result!r}")
        exe = build(programs["recover"].replace("io.readLine()", "io.readLineAsync()", 1))
        check(exe, b"a\xff\nok\n", b"encoding:0:1|ok|EOF", "Async encoding recovery")
        failure = programs["writeFailure"]
        build(failure.replace("print(42)", "console.printAsync(42)")
              .replace("console.write(", "console.writeAsync(")
              .replace("console.writeError(", "console.writeErrorAsync("))
        result = run(build_probe("console_write_probe.c"))
        if result.returncode:
            raise RuntimeError(f"Async write failure reporting changed: {result!r}")
        for body, expected in (('atomic { io.writeAsync("x"); }', "atomic"),
                               ('try {} finally { io.readLineAsync(); }', "finally")):
            source.write_text('module app; import std.console as io; void main() { ' + body + ' }')
            status, text = run_command([compiler, "--emit-c", source, generated], root)
            if not status or expected not in text:
                raise RuntimeError(f"Missing async console restriction: {text}")
        print("PASS asynchronous scheduling, encoding, partial output and suspension restrictions", flush=True)

        exe = build(programs["basicCallables"])
        runtime = generated.read_bytes()
        if b"meo_child_new(" in runtime or b"meoChildCreate(" in runtime or b"meoProcessCount(" not in runtime:
            raise RuntimeError("Expected process arguments without child management")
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

        exe = build((FIXTURES / "language/functions/runtime/standard_callables.meo").read_text(encoding="utf-8"))
        for data, output in ((b"\n", b"|EOF"), (b"\xff\nnext\n", b"encoding|next"),
                             ("Hé\n😀".encode(), "Hé|😀".encode())):
            result = run(exe, data, ["argument", "second"])
            if (result.returncode, result.stdout, result.stderr) != (2, output, b"argumentexitCode"):
                raise RuntimeError(f"Stored or forwarded function reference failed: {result!r}")
        probe = build_probe()
        sweep(probe, b"first\nsecond", b"first|second", "Forwarded callable", 2, b"{index}exitCode")
        sweep(probe, b"\xff\nnext\n", b"encoding|next", "Forwarded recovery", 2, b"{index}exitCode")

        # Generic printing owns formatting temporaries even when the input is absent.
        build((FIXTURES / "stdlib/process/runtime/console_print.meo").read_text(encoding="utf-8"))
        cases = json.loads((ROOT / "tests/runtime/cases/runtime_cases.json").read_text(encoding="utf-8"))
        output = next(case["Output"] for case in cases if case["Name"] == "console_print")
        sweep(build_probe(), b"", output.encode().replace(b"\n", newline) + newline, "Generic print")

        def reject_reference(signature, expression, error, invocation=""):
            source.write_text("module app; import std.console as io; import std.process as cli; "
                              f"alias Test = {signature}; void main() {{ Test refValue = {expression}; {invocation} }}")
            status, text = run_command([compiler, "--emit-c", source, generated], root)
            if status != 1 or error not in text:
                raise RuntimeError(f"Expected {error} for {expression}: {status} {text}")

        for signature, target in (("string Function()", "io.readLine"),
                                  ("void Function(int64)", "io.write"),
                                  ("void Function()", "io.writeError"),
                                  ("uint64 Function()", "cli.argumentCount"),
                                  ("string Function(bool)", "cli.argumentAt"),
                                  ("void Function(uint32)", "cli.setExitCode")):
            reject_reference(signature, target, "does not match callable 'Test'")
        for signature, target in (("void Function(string, int64, string)", "io._send"),
                                  ("int64 Function()", "cli._argumentCount"),
                                  ("string Function(int64, string)", "cli._argumentAt"),
                                  ("void Function(uint32)", "cli._setExitCode")):
            reject_reference(signature, target, "private to module")
        reject_reference("void Function(string)", "io.write", "callable arguments do not have names",
                         'refValue(textValue2 = "bad");')
        print("PASS standard callable signature, privacy and argument diagnostics", flush=True)

        build(programs["callableTrace"])
        probe = build_probe()
        for data, exception, function, call in ((b"\xff", "ConsoleError", "readLine", "readValue()"),
                                                 (b"", "ProcessError", "setExitCode", "setValue(-1)")):
            result = run(probe, data)
            line = next(i for i, text in enumerate(programs["callableTrace"].splitlines(), 1) if call in text)
            frames = result.stderr.decode(errors="replace").splitlines()
            if (result.returncode != 1 or result.stdout or len(frames) != 3 or
                    f"uncaught exception '{exception}'" not in frames[0] or
                    f"at {function} (" not in frames[1] or "api.meo:" not in frames[1] or
                    "at main (" not in frames[2] or not frames[2].endswith(f"main.meo:{line})")):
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
        for boundary in (256, 512):
            for tail in (b"\r\n", "😀\n".encode()):
                data = b"x" * (boundary - 1) + tail
                check(exe, data, data.rstrip(b"\r\n"), "Line split at buffer growth")
        check(exe, b"a\x00b\n", b"a\x00b", "Console write did not preserve an embedded NUL")
        payload = b"a\x00b" * 2048
        sweep(build_probe(), payload + b"\n", payload, "Console read/write handoff")
        exe = build(programs["parseInput"])
        for data, expected in ((b"1\x002\n", b"-1"), (b"-42\n", b"-42"),
                               (b"9223372036854775808\n", b"-1")):
            check(exe, data, expected + newline, "Console integer parsing failed")

        exe = build((ROOT / "examples" / "78_console_input" / "app" / "main.meo").read_text(encoding="utf-8"))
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
            check(app / ("main.exe" if os.name == "nt" else "main"), data, expected, "Directly compiled console example failed")
        sweep(build_probe(), b"invalid\n 42 \n",
              b"Enter an integer: Please enter a valid int64." + newline + b"Enter an integer: You entered: 42" + newline,
              "Console example allocation failure")

        build(programs["writeFailure"])
        result = run(build_probe("console_write_probe.c"))
        if result.returncode:
            raise RuntimeError(f"Console write error probe failed: {result.stderr!r}")

        if os.name != "nt":
            print("PASS redirected console I/O, Unicode, errors, flushing and cleanup", flush=True)
            return

        build(programs["echo"])  # The native boundary probe uses both directions.
        result = run(build_probe("console_boundary_probe.c"), arguments=["count", "single"])
        if (result.returncode, result.stdout, result.stderr) != (0, b"", b"visibleallocation attempts 0" + newline):
            raise RuntimeError(f"Expected allocation-free Windows console operations: {result!r}")
        print("PASS terminal Unicode boundaries, error recovery, short writes and flush failures", flush=True)

        terminal_app, terminal_probe = root / "terminal-app.exe", root / "terminal-probe.exe"
        require([cc, "-std=c99", *flags, "-o", terminal_probe, FIXTURES / "stdlib/process/providers/console_terminal_probe.c"],
                "Windows pseudo-console probe build failed")
        for mode in ("sync", "async"):
            program = programs["terminal"]
            if mode == "async":
                for method in ("write", "writeError", "readLine"):
                    program = program.replace(f"console.{method}(", f"console.{method}Async(")
            build(program)
            require([cc, "-std=c99", *flags, "-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", terminal_app,
                     FIXTURES / "stdlib/process/providers/console_terminal_app.c"], "Windows pseudo-console program build failed")
            for arguments in ([terminal_app], [terminal_app, "partial"]):
                result = run(terminal_probe, arguments=arguments)
                if result.returncode == 77:
                    print("SKIP Windows pseudo-console tests: API unavailable", flush=True)
                    return
                if result.returncode:
                    raise RuntimeError(f"Windows {mode} pseudo-console failed: {result.stderr!r}")
        build(cancel)
        require([cc, "-std=c99", *flags, "-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", terminal_app,
                 FIXTURES / "stdlib/process/providers/console_terminal_app.c"], "Terminal cancellation build failed")
        result = run(terminal_probe, arguments=[terminal_app, "cancel"])
        if result.returncode:
            raise RuntimeError(f"Pending terminal cancellation failed: {result.stderr!r}")
        print("PASS console line input, prompt flushing, Unicode, errors, and cleanup", flush=True)


if __name__ == "__main__":
    main()
