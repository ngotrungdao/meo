"""Small scripted LSP stdio client used by protocol and feature tests."""

from collections import deque
import json
import queue
import subprocess
import threading
import time


class LspClientError(RuntimeError):
    pass


class LspClient:
    def __init__(self, command, cwd=None, env=None):
        self.process = subprocess.Popen(
            command, cwd=cwd, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE)
        self._next_id = 1
        self._messages = queue.Queue()
        self._pending = deque()
        self._stderr = []
        self._reader = threading.Thread(target=self._read_loop, daemon=True)
        self._stderr_reader = threading.Thread(target=self._stderr_loop, daemon=True)
        self._reader.start()
        self._stderr_reader.start()

    def _read_message(self):
        headers = {}
        while True:
            line = self.process.stdout.readline()
            if not line:
                raise EOFError("LSP stdout closed")
            if line in (b"\r\n", b"\n"):
                break
            text = line.decode("ascii", errors="replace").rstrip("\r\n")
            if ":" in text:
                name, value = text.split(":", 1)
                headers[name.strip().lower()] = value.strip()
        if "content-length" not in headers:
            raise LspClientError("missing Content-Length in server message")
        length = int(headers["content-length"])
        body = self.process.stdout.read(length)
        if body is None or len(body) != length:
            raise EOFError("truncated LSP message body")
        return json.loads(body.decode("utf-8"))

    def _read_loop(self):
        try:
            while True:
                self._messages.put(("message", self._read_message()))
        except EOFError as error:
            self._messages.put(("eof", str(error)))
        except Exception as error:  # noqa: BLE001 - surfaced to the test thread.
            self._messages.put(("error", repr(error)))

    def _stderr_loop(self):
        while True:
            chunk = self.process.stderr.read(4096)
            if not chunk:
                break
            self._stderr.append(chunk.decode("utf-8", errors="replace"))

    @property
    def stderr(self):
        return "".join(self._stderr)

    def _send_bytes(self, data):
        try:
            self.process.stdin.write(data)
            self.process.stdin.flush()
        except (BrokenPipeError, OSError) as error:
            raise LspClientError("cannot write to LSP server: " + str(error)) from error

    def send_raw(self, data):
        self._send_bytes(data)

    def send_message(self, message):
        payload = json.dumps(message, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        self._send_bytes(b"Content-Length: %d\r\n\r\n" % len(payload) + payload)

    def send_request(self, method, params=None, request_id=None):
        if request_id is None:
            request_id = self._next_id
            self._next_id += 1
        message = {"jsonrpc": "2.0", "id": request_id, "method": method}
        if params is not None:
            message["params"] = params
        self.send_message(message)
        return request_id

    def send_notification(self, method, params=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        self.send_message(message)

    def _receive_new(self, timeout=5.0):
        kind, value = self._messages.get(timeout=timeout)
        if kind == "eof":
            raise LspClientError("LSP server closed stdout")
        if kind == "error":
            raise LspClientError("LSP reader failed: " + value)
        return value

    def receive(self, timeout=5.0):
        if self._pending:
            return self._pending.popleft()
        return self._receive_new(timeout)

    def wait_for(self, predicate, timeout=10.0, label="message"):
        deadline = time.monotonic() + timeout
        for index, message in enumerate(self._pending):
            if predicate(message):
                del self._pending[index]
                return message
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise LspClientError(
                    "timed out waiting for " + label + "; stderr=" + repr(self.stderr))
            message = self._receive_new(timeout=remaining)
            if predicate(message):
                return message
            self._pending.append(message)

    def response(self, request_id, timeout=10.0):
        return self.wait_for(
            lambda message: message.get("id") == request_id and "method" not in message,
            timeout, f"response to request {request_id}")

    def request(self, method, params=None, timeout=10.0):
        return self.response(self.send_request(method, params), timeout)

    def notification(self, method, predicate=None, timeout=10.0):
        return self.wait_for(
            lambda message: message.get("method") == method and
            (predicate is None or predicate(message)),
            timeout, "notification " + method)

    def wait_exit(self, timeout=5.0):
        try:
            return self.process.wait(timeout=timeout)
        except subprocess.TimeoutExpired as error:
            raise LspClientError("LSP server did not exit") from error

    def close(self):
        if self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(timeout=2)
        for stream in (self.process.stdin, self.process.stdout, self.process.stderr):
            try:
                if stream:
                    stream.close()
            except OSError:
                pass
        self._reader.join(timeout=1)
        self._stderr_reader.join(timeout=1)
