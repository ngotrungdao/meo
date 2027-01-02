#!/usr/bin/env python3
"""Verify Linux and macOS child streams, errors, and allocation/descriptor cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import errno
import os
import re
import subprocess
import sys
import tempfile

from tests.platform.linux.posix_process_arguments import check_process_arguments


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    parser.add_argument("--sanitize", action="store_true", help="Check path search with ASan and UBSan")
    parser.add_argument("--leaks", action="store_true", help="Check an uninstrumented path search with macOS leaks")
    args = parser.parse_args()
    compiler, clang, cc = args.compiler.resolve(), args.clang.resolve(), args.cc.resolve()
    env = dict(os.environ, MEO_CLANG=str(clang))
    env.pop("MEO_PROCESS_FAULT", None)
    check_process_arguments(compiler, cc, env)
    with tempfile.TemporaryDirectory(prefix="meo-posix-process-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, generated, executable = app / "main.meo", root / "program.c", app / "main"

        def run(command, status=0, expected=None, environment=env, pass_fds=()):
            result = subprocess.run([str(value) for value in command], cwd=root, env=environment,
                                    capture_output=True, text=True, timeout=30, pass_fds=pass_fds)
            if result.returncode != status or (expected is not None and result.stdout != expected):
                raise RuntimeError(f"{command} fault={environment.get('MEO_PROCESS_FAULT')}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        def build(program):
            source.write_text(program, encoding="utf-8")
            run([compiler, source])

        build((ROOT / "examples" / "89_process_streams" / "app" / "main.meo").read_text(encoding="utf-8"))
        result = run([executable, "/bin/sh", "-c", "printf '\\101\\000\\377'; printf '\\041' >&2; exit 7"])
        if sorted(result.stdout.splitlines()) != sorted(
                ["stdout byte: 65", "stdout byte: 0", "stdout byte: 255", "stderr byte: 33", "exit: 7"]):
            raise RuntimeError(f"Incorrect binary child streams: {result.stdout}")
        run([executable, "/does-not-exist"], status=1, expected=f"process error: start:{errno.ENOENT}\n")
        run([executable, "/bin/sh", "-c", "kill -TERM $$"], expected="exit: 143\n")
        script = root / "no-shebang"
        script.write_text("echo should-not-run\n", encoding="utf-8")
        script.chmod(0o755)
        run([executable, script], status=1, expected=f"process error: start:{errno.ENOEXEC}\n")
        lookup = dict(env, PATH=f"{root}:/bin:/usr/bin")
        run([executable, script.name], status=1, expected=f"process error: start:{errno.ENOEXEC}\n",
            environment=lookup)
        if args.sanitize or args.leaks:
            source.write_text("""module app;
import std.process as p;
import std.console { print };
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    try { own p.ChildProcess invalidOwner = new p.ChildProcess("no-shebang", argsView); }
    catch (p.ProcessError errorValue) { print(errorValue.operationValue); print(errorValue.codeValue); }
    own p.ChildProcess childOwner = new p.ChildProcess("true", argsView);
    childOwner.wait(p.StreamReady.Exit, -1);
    print(childOwner.exitCode());
}
""", encoding="utf-8")
            run([compiler, "--emit-c", source, generated])
            command = [cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", generated, "-lm", "-o", root / "search"]
            if args.sanitize:
                run(command + ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"])
                run([root / "search"], expected=f"start\n{errno.ENOEXEC}\n0\n", environment=lookup)
            if args.leaks:
                run(command)
                report = run(["leaks", "--atExit", "--", root / "search"], environment=lookup)
                if "0 leaks for 0 total leaked bytes" not in report.stdout + report.stderr:
                    raise RuntimeError(report)
            print("PASS path search cleanup after rejected and successful launch")
        script.write_text("#!/bin/sh\nexit 23\n", encoding="utf-8")
        run([executable, script.name], expected="exit: 23\n", environment=lookup)
        run([executable, script.name], expected="exit: 23\n", environment=dict(env, PATH=":/bin"))
        script.chmod(0o644)
        run([executable, script.name], status=1, expected=f"process error: start:{errno.EACCES}\n",
            environment=lookup)
        run([executable, "sh", "-c", "exit 17"], expected="exit: 17\n", environment=lookup)
        inherited_default = env.copy()
        inherited_default.pop("PATH", None)
        run([executable, "sh", "-c", "exit 19"], expected="exit: 19\n", environment=inherited_default)
        inherited = os.open(root / "inherited", os.O_CREAT | os.O_RDWR, 0o600)
        try:
            program = (f"import os, errno\ntry: os.fstat({inherited})\n"
                       "except OSError as e:\n assert e.errno == errno.EBADF\n print('closed', end='')\n"
                       "else: print('leaked', end='')")
            result = run([executable, sys.executable, "-c", program], pass_fds=(inherited,))
            expected = [f"stdout byte: {value}" for value in b"closed"] + ["exit: 0"]
            if sorted(result.stdout.splitlines()) != sorted(expected):
                raise RuntimeError(f"Child inherited an unrelated descriptor: {result.stdout}")
        finally:
            os.close(inherited)

        build((ROOT / "examples" / "90_process_utf8" / "app" / "main.meo").read_text(encoding="utf-8"))
        result = run([executable, "/bin/sh", "-c", "cat; printf error >&2"])
        if result.stdout != "Hello from Meo!\n" or result.stderr != "error\nexit: 0\n":
            raise RuntimeError(f"Full-duplex child streams were incorrect: {result.stdout!r} {result.stderr!r}")
        program = ("import sys; sys.stdout.write('x'*262144); sys.stdout.flush(); "
                   "sys.stderr.write('y'*262144); sys.stderr.flush(); "
                   "sys.stdout.write(sys.stdin.read())")
        result = run([executable, sys.executable, "-c", program])
        if result.stdout != "x" * 262144 + "Hello from Meo!\n" or result.stderr != "y" * 262144 + "\nexit: 0\n":
            raise RuntimeError("Full-duplex child streams lost data under backpressure")

        build("""\
module app; import std.console { print }; import std.process as p;
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    argsOwner.add("-c"); argsOwner.add("exec 0<&-; printf x; sleep 30");
    own p.ChildProcess childOwner = new p.ChildProcess("/bin/sh", argsView);
    own NativeBuffer buffer = new NativeBuffer(1);
    weak NativeBuffer bufferView = buffer;
    childOwner.wait(p.StreamReady.Stdout, -1);
    print(childOwner.readStdout(bufferView, 0, 1));
    try { childOwner.writeStdin(bufferView, 0, 1); }
    catch (p.ProcessError argumentsError) { print(argumentsError.operationValue); print(argumentsError.codeValue); }
}
""")
        run([executable], expected=f"1\nwrite\n{errno.EPIPE}\n")

        pidfile = root / "child.pid"
        build("""\
module app; import std.console { print }; import std.process as p;
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    argsOwner.add("-c"); argsOwner.add("echo $$ > child.pid; printf x; exec sleep 30");
    {
        own p.ChildProcess childOwner = new p.ChildProcess("/bin/sh", argsView);
        own NativeBuffer buffer = new NativeBuffer(1);
        weak NativeBuffer bufferView = buffer;
        print(childOwner.wait(p.StreamReady.Exit, 0) == p.StreamReady.none);
        childOwner.wait(p.StreamReady.Stdout, -1);
        print(childOwner.readStdout(bufferView, 0, 1));
    }
    print("cleaned");
}
""")
        run([executable], expected="true\n1\ncleaned\n")
        pid = int(pidfile.read_text(encoding="ascii"))
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            pass
        else:
            raise RuntimeError(f"Child process {pid} survived scope cleanup")

        (root / "nul-arg").write_bytes(b"a\x00b")
        build("""\
module app; import std.console { print }; import std.process as p; import std.filesystem as fs;
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    argsOwner.add(fs.readText("nul-arg"));
    try { own p.ChildProcess badOwner = new p.ChildProcess("/usr/bin/true", argsView); }
    catch (p.ProcessError flagsError) { print(flagsError.operationValue); print(flagsError.codeValue); }
    argsOwner.clear();
    own p.ChildProcess childOwner = new p.ChildProcess("/usr/bin/true", argsView);
    try { childOwner.wait(p.StreamReady.none, 0); }
    catch (p.ProcessError timeoutError) { print(timeoutError.operationValue); print(timeoutError.codeValue); }
    try { childOwner.wait(p.StreamReady.Exit, -2); }
    catch (p.ProcessError errorValue) { print(errorValue.operationValue); print(errorValue.codeValue); }
}
""")
        run([executable], expected=f"arguments\n{errno.EINVAL}\nrange\n{errno.EINVAL}\nrange\n{errno.EINVAL}\n")

        build("""\
module app; import std.console { print }; import std.process as p;
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    try {
        own p.ChildProcess childOwner = new p.ChildProcess("true", argsView);
        childOwner.wait(p.StreamReady.Exit, -1);
        print(childOwner.exitCode());
    } catch (p.ProcessError errorValue) { print(errorValue.operationValue); print(errorValue.codeValue); }
}
""")
        run([compiler, "--emit-c", source, generated])
        probe = root / "probe"
        run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DPROCESS_ARGUMENT_PROBE",
             "-I", root, "-I", FIXTURES, "-o", probe, FIXTURES / "platform/linux/providers/linux_process_probe.c", "-lm"])
        run([probe, 0], expected="0\n")
        for fault, expected in (("pipe1", f"pipe\n{errno.EMFILE}\n"), ("pipe2", f"pipe\n{errno.EMFILE}\n"),
                                ("pipe3", f"pipe\n{errno.EMFILE}\n"), ("fcntl", f"pipe\n{errno.EIO}\n"),
                                ("actions-init", f"start\n{errno.ENOMEM}\n"),
                                ("actions-dup", f"start\n{errno.EACCES}\n"),
                                ("actions-destroy", f"start\n{errno.EIO}\n"), ("spawn", f"start\n{errno.EACCES}\n"),
                                ("close", f"close\n{errno.EIO}\n")):
            run([probe, 0], expected=expected, environment=dict(env, MEO_PROCESS_FAULT=fault))
        for failure in range(1, 128):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout == "0\n" and not result.stderr:
                if failure == 1:
                    raise RuntimeError("Child allocation sweep exercised no failures")
                break
            if (result.returncode != 1 or not re.search(r"MEO .*(allocation|storage|weak handle acquisition).*failed", result.stderr)
                    or "leaked" in result.stderr or "allocation accounting mismatch" in result.stderr):
                raise RuntimeError(f"Child allocation failure {failure} failed: {result.stdout}{result.stderr}")
        else:
            raise RuntimeError("Child allocation sweep exceeded its limit")
        build("""\
module app; import std.console { print }; import std.process as p;
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    own p.ChildProcess childOwner = new p.ChildProcess("/bin/cat", argsView);
    own NativeBuffer buffer = new NativeBuffer(1);
    weak NativeBuffer bufferView = buffer;
    try { print(childOwner.writeStdin(bufferView, 0, 1)); }
    catch (p.ProcessError errorValue) { print(errorValue.operationValue); print(errorValue.codeValue); }
}
""")
        run([compiler, "--emit-c", source, generated])
        run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DPROCESS_ARGUMENT_PROBE",
             "-I", root, "-I", FIXTURES, "-o", probe, FIXTURES / "platform/linux/providers/linux_process_probe.c", "-lm"])
        for fault, expected in (("write-zero", f"write\n{errno.EIO}\n"), ("write-again", "0\n"),
                                ("write-interrupted", "1\n")):
            run([probe, 0], expected=expected, environment=dict(env, MEO_PROCESS_FAULT=fault))
        build("""\
module app; import std.console { print }; import std.process as p;
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    argsOwner.add("-c"); argsOwner.add("echo $$ > child.pid; printf x; exec sleep 30");
    own p.ChildProcess childOwner = new p.ChildProcess("/bin/sh", argsView);
    own NativeBuffer buffer = new NativeBuffer(1);
    weak NativeBuffer bufferView = buffer;
    childOwner.wait(p.StreamReady.Stdout, -1);
    childOwner.readStdout(bufferView, 0, 1);
    string messageValue = `value:${buffer[0]}`;
    print(messageValue);
}
""")
        run([compiler, "--emit-c", source, generated])
        run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DPROCESS_ARGUMENT_PROBE",
             "-I", root, "-I", FIXTURES, "-o", probe, FIXTURES / "platform/linux/providers/linux_process_probe.c", "-lm"])
        saw_live_child_failure = False
        for failure in range(1, 128):
            pidfile.unlink(missing_ok=True)
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=30)
            if pidfile.exists():
                pid = int(pidfile.read_text(encoding="ascii"))
                try:
                    os.kill(pid, 0)
                except ProcessLookupError:
                    saw_live_child_failure |= result.returncode == 1
                else:
                    raise RuntimeError(f"Child {pid} survived allocation-failure cleanup")
            if result.returncode == 0 and result.stdout == "value:120\n" and not result.stderr:
                break
            if (result.returncode != 1 or not re.search(r"MEO .*(allocation|storage|weak handle acquisition).*failed", result.stderr)
                    or "leaked" in result.stderr or "allocation accounting mismatch" in result.stderr):
                raise RuntimeError(f"Live child allocation failure {failure} failed: {result.stdout}{result.stderr}")
        else:
            raise RuntimeError("Live child allocation sweep exceeded its limit")
        if not saw_live_child_failure:
            raise RuntimeError("Allocation sweep did not fail after the child started")
        print(f"PASS POSIX child streams, cleanup, and {failure - 1} allocation failures")


if __name__ == "__main__":
    main()
