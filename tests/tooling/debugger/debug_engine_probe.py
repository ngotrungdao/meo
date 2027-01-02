#!/usr/bin/env python3
"""Milestone 0 spike: drive LLDB DAP against generated C compiled with -g -O0.

This does not test Meo source debugging. It proves the selected native engine
can launch, break, inspect a frame/local and continue a generated program.
"""

import argparse
from collections import deque
import json
import os
from pathlib import Path
import queue
import shutil
import subprocess
import tempfile
import threading
import time


SPIKE_SOURCE = """module m0_probe;

int64 add(int64 aValue, int64 bValue) {
    int64 sumValue = aValue + bValue;
    return sumValue;
}

void main() {
    int64 valueData = add(1, 2);
    if (valueData == 999) {
        return;
    }
}
"""


class Dap:
    def __init__(self, command, cwd, log_path):
        self._stderr = open(log_path, "wb")
        self.process = subprocess.Popen(command, cwd=cwd, stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=self._stderr)
        self.sequence = 0
        self.sent_sequences = set()
        self.history = []
        self.pending = deque()
        self.received = queue.Queue()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        try:
            while True:
                headers = {}
                while True:
                    line = self.process.stdout.readline()
                    if not line:
                        raise EOFError("LLDB DAP closed stdout")
                    if line in (b"\r\n", b"\n"):
                        break
                    key, _, value = line.decode("ascii").partition(":")
                    headers[key.lower()] = value.strip()
                length = int(headers["content-length"])
                data = self.process.stdout.read(length)
                if len(data) != length:
                    raise EOFError("truncated DAP body")
                self.received.put(("message", json.loads(data)))
        except BaseException as error:
            self.received.put(("error", str(error)))

    def send(self, command, arguments=None):
        self.sequence += 1
        self.sent_sequences.add(self.sequence)
        payload = {"seq": self.sequence, "type": "request", "command": command}
        if arguments is not None:
            payload["arguments"] = arguments
        body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        self.process.stdin.write(b"Content-Length: %d\r\n\r\n" % len(body) + body)
        self.process.stdin.flush()
        return self.sequence

    def receive(self, timeout=30):
        kind, value = self.received.get(timeout=timeout)
        if kind == "error":
            raise RuntimeError("DAP reader failed: " + value)
        self.history.append(value)
        if os.environ.get("MEO_DAP_TRACE"):
            print("DAP <- " + json.dumps(value, separators=(",", ":")), flush=True)
        return value

    def response(self, sequence, timeout=30):
        return self._wait_for(
            lambda message: message.get("type") == "response" and
            message.get("request_seq") == sequence,
            timeout, f"response for DAP request {sequence}")

    def event(self, name, timeout=30):
        return self._wait_for(
            lambda message: message.get("type") == "event" and message.get("event") == name,
            timeout, f"DAP event {name}")

    def _wait_for(self, matches, timeout, description):
        deadline = time.monotonic() + timeout
        while True:
            for _ in range(len(self.pending)):
                message = self.pending.popleft()
                if matches(message):
                    return message
                self.pending.append(message)
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"no {description}")
            message = self.receive(remaining)
            if matches(message):
                return message
            self.pending.append(message)

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait(timeout=15)
        self.process.stdin.close()
        self.process.stdout.close()
        self._stderr.close()


def version(executable):
    result = subprocess.run([str(executable), "--version"], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT)
    return result.stdout.decode("utf-8", errors="replace").splitlines()[:4]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path, required=True)
    parser.add_argument("--clang-arg", action="append", default=[])
    parser.add_argument("--dsymutil", type=Path,
                        help="macOS: compile via a retained object file and external dSYM")
    parser.add_argument("--codesign", type=Path,
                        help="macOS: ad-hoc sign the probe with debugger entitlement")
    parser.add_argument("--entitlements", type=Path,
                        help="macOS: get-task-allow entitlement plist for this probe")
    parser.add_argument("--work-dir", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    clang = args.clang.resolve()
    lldb_dap = args.lldb_dap.resolve()
    if not lldb_dap.is_file():
        raise RuntimeError(f"LLDB DAP not found: {lldb_dap}")
    if args.work_dir:
        work = args.work_dir.resolve()
        work.mkdir(parents=True, exist_ok=True)
        temp = None
    else:
        temp = tempfile.TemporaryDirectory(prefix="meo-m0-debugger-")
        work = Path(temp.name)
    root = work / "m0_probe"
    if root.exists():
        shutil.rmtree(root)
    created = subprocess.run([str(compiler), "create", "cli", "m0_probe"], cwd=work,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if created.returncode:
        raise RuntimeError("meo create failed: " + created.stderr.decode("utf-8", "replace"))
    source = root / "src" / "m0_probe" / "main.meo"
    source.write_text(SPIKE_SOURCE, encoding="utf-8")
    generated = root / "spike.c"
    emitted = subprocess.run([str(compiler), "--emit-c", str(source), str(generated)], cwd=root,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if emitted.returncode:
        raise RuntimeError("meo --emit-c failed: " + emitted.stderr.decode("utf-8", "replace"))
    lines = generated.read_text(encoding="utf-8").splitlines()
    markers = [index for index, line in enumerate(lines, 1) if line.strip() == "meo_source_line = 5;"]
    if len(markers) != 1:
        raise RuntimeError(f"expected one generated marker for source line 5; got {markers}")
    breakpoint_line = markers[0]
    executable = root / ("spike.exe" if os.name == "nt" else "spike")
    if args.dsymutil:
        obj = root / "spike.o"
        compile_command = [str(clang), *args.clang_arg, "-g", "-O0", "-std=c99",
                           "-c", str(generated), "-o", str(obj)]
        compiled = subprocess.run(compile_command, cwd=root, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE)
        if compiled.returncode:
            raise RuntimeError("debug C compile failed:\n" + compiled.stderr.decode("utf-8", "replace"))
        link_command = [str(clang), str(obj), *args.clang_arg, "-o", str(executable)]
        linked = subprocess.run(link_command, cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if linked.returncode:
            raise RuntimeError("debug C link failed:\n" + linked.stderr.decode("utf-8", "replace"))
        symbolized = subprocess.run([str(args.dsymutil), str(executable), "-o",
                                     str(executable) + ".dSYM"], cwd=root,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if symbolized.returncode:
            raise RuntimeError("dsymutil failed:\n" + symbolized.stderr.decode("utf-8", "replace"))
    else:
        compile_command = [str(clang), *args.clang_arg, "-g", "-O0", "-std=c99",
                           "-o", str(executable), str(generated)]
        compiled = subprocess.run(compile_command, cwd=root, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE)
        if compiled.returncode:
            raise RuntimeError("debug C compile failed:\n" + compiled.stderr.decode("utf-8", "replace"))
    if args.codesign:
        if not args.entitlements:
            raise RuntimeError("--codesign requires --entitlements")
        signed = subprocess.run([str(args.codesign), "--force", "--sign", "-",
                                 "--entitlements", str(args.entitlements), str(executable)],
                                cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if signed.returncode:
            raise RuntimeError("codesign failed:\n" + signed.stderr.decode("utf-8", "replace"))

    log_path = root / "lldb-dap.stderr.log"
    dap = Dap([str(lldb_dap), "--no-lldbinit"], root, log_path)
    try:
        initialize = dap.send("initialize", {
            "clientID": "meo-engine-probe", "adapterID": "lldb",
            "linesStartAt1": True, "columnsStartAt1": True, "pathFormat": "path",
            "supportsVariableType": True, "supportsRunInTerminalRequest": False,
            "supportsConfigurationDoneRequest": True,
            "supportsConditionalBreakpoints": True,
            "supportsHitConditionalBreakpoints": True,
            "supportsEvaluateForHovers": True,
            "supportsSetVariable": True,
            "supportsFunctionBreakpoints": True,
            "supportsStepBack": False,
        })
        reply = dap.response(initialize)
        if not reply.get("success"):
            raise RuntimeError(f"initialize failed: {reply}")
        launch = dap.send("launch", {"program": str(executable)})
        dap.event("initialized", timeout=60)
        breakpoints = dap.send("setBreakpoints", {
            "source": {"path": str(generated)}, "breakpoints": [{"line": breakpoint_line}],
        })
        reply = dap.response(breakpoints)
        if not reply.get("success") or not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
            raise RuntimeError(f"breakpoint was not verified: {reply}")
        configured = dap.send("configurationDone", {})
        reply = dap.response(configured)
        if not reply.get("success"):
            raise RuntimeError(f"configurationDone failed: {reply}")
        reply = dap.response(launch, timeout=60)
        if not reply.get("success"):
            raise RuntimeError(f"launch failed: {reply}")
        stopped = dap.event("stopped", timeout=60)
        thread_id = stopped["body"]["threadId"]
        threads = dap.response(dap.send("threads", {}))
        stack = dap.response(dap.send("stackTrace", {"threadId": thread_id, "startFrame": 0, "levels": 4}))
        frames = stack["body"]["stackFrames"]
        if not frames:
            raise RuntimeError("stop had no stack frames: " + json.dumps(stack))
        top = frames[0]
        if Path(top["source"]["path"]).resolve() != generated.resolve() or top["line"] != breakpoint_line:
            raise RuntimeError(f"unexpected top frame: {top}")
        scopes = dap.response(dap.send("scopes", {"frameId": top["id"]}))
        scope_list = scopes["body"]["scopes"]
        local_scope = next((scope for scope in scope_list if scope.get("name") == "Locals"), None)
        if not local_scope or not local_scope.get("variablesReference"):
            raise RuntimeError("no Locals scope: " + json.dumps(scopes))
        locals_reply = dap.response(dap.send("variables", {
            "variablesReference": local_scope["variablesReference"]}))
        variables = locals_reply["body"]["variables"]
        expected_name = "meo_v_" + "sumValue".encode("utf-8").hex()
        local = next((variable for variable in variables if variable.get("name") == expected_name), None)
        if not local or local.get("value") != "3":
            raise RuntimeError(f"expected {expected_name}=3 in locals; got {variables}")
        continued = dap.send("continue", {"threadId": thread_id})
        exited = dap.event("exited", timeout=30)
        dap.response(continued)
        print("LLDB DAP ENGINE PROBE PASS")
        compiler_help = subprocess.run([str(compiler), "help"], stdout=subprocess.PIPE,
                                       stderr=subprocess.STDOUT)
        print("compiler:", compiler)
        print("compiler help:", compiler_help.stdout.decode("utf-8", errors="replace").splitlines()[0]
              if compiler_help.stdout else "<no help>")
        print("clang:", " | ".join(version(clang)))
        print("lldb-dap:", " | ".join(version(lldb_dap)))
        print(f"breakpoint generated C line: {breakpoint_line}")
        print(f"top frame: {top.get('name')} at {Path(top['source']['path']).name}:{top['line']}")
        print(f"locals scope entries: {len(variables)}")
        print(f"expected raw local: {expected_name}={local['value']}")
        print(f"threads: {len(threads['body']['threads'])}; exit code: {exited.get('body', {}).get('exitCode')}")
        if args.work_dir:
            print(f"retained work directory: {root}")
    finally:
        dap.close()
        if temp:
            temp.cleanup()


if __name__ == "__main__":
    main()
