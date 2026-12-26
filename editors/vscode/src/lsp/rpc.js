"use strict";

const childProcess = require("child_process");


class JsonRpcConnection {
  constructor(options) {
    this.command = options.command;
    this.args = options.args || [];
    this.cwd = options.cwd;
    this.onNotification = options.onNotification || (() => {});
    this.onError = options.onError || (() => {});
    this.onStderr = options.onStderr || (() => {});
    this.nextId = 1;
    this.pending = new Map();
    this.buffer = Buffer.alloc(0);
    this.exited = false;
    this.stopping = false;
    this.child = childProcess.spawn(this.command, this.args, {
      cwd: this.cwd,
      windowsHide: true,
      stdio: ["pipe", "pipe", "pipe"],
    });
    this.child.stdout.on("data", chunk => this._receive(chunk));
    this.child.stderr.on("data", chunk => this.onStderr(chunk.toString()));
    this.child.on("error", error => this._fail(error));
    this.child.on("close", (code, signal) => {
      this.exited = true;
      if (!this.stopping) options.onExit?.(code, signal);
      this._fail(new Error(
        `language server exited (${signal ? "signal " + signal : "code " + code})`));
    });
    this.child.stdin.on("error", () => {});
  }

  _fail(error) {
    for (const pending of this.pending.values()) {
      if (pending.timer) clearTimeout(pending.timer);
      pending.subscription?.dispose();
      pending.reject(error);
    }
    this.pending.clear();
    if (!this.stopping) this.onError(error);
  }

  _receive(chunk) {
    this.buffer = Buffer.concat([this.buffer, chunk]);
    for (;;) {
      const separator = this.buffer.indexOf("\r\n\r\n");
      if (separator < 0) return;
      const header = this.buffer.slice(0, separator).toString("ascii");
      const match = /(?:^|\r\n)Content-Length:\s*(\d+)/iu.exec(header);
      if (!match) {
        this.buffer = Buffer.alloc(0);
        this.onError(new Error("language server sent a message without Content-Length"));
        return;
      }
      const length = Number(match[1]);
      const start = separator + 4;
      if (this.buffer.length < start + length) return;
      const body = this.buffer.slice(start, start + length).toString("utf8");
      this.buffer = this.buffer.slice(start + length);
      let message;
      try {
        message = JSON.parse(body);
      } catch (error) {
        this.onError(new Error("language server sent invalid JSON: " + error.message));
        continue;
      }
      this._dispatch(message);
    }
  }

  _dispatch(message) {
    if (message && Object.prototype.hasOwnProperty.call(message, "method")) {
      if (Object.prototype.hasOwnProperty.call(message, "id")) {
        this._write({
          jsonrpc: "2.0", id: message.id,
          error: { code: -32601, message: "method not found" },
        });
      } else {
        this.onNotification(message.method, message.params || {});
      }
      return;
    }
    if (!message || !Object.prototype.hasOwnProperty.call(message, "id")) return;
    const pending = this.pending.get(message.id);
    if (!pending) return;
    this.pending.delete(message.id);
    if (pending.timer) clearTimeout(pending.timer);
    pending.subscription?.dispose();
    if (message.error) {
      const error = new Error(message.error.message || "JSON-RPC request failed");
      error.code = message.error.code;
      pending.reject(error);
    } else {
      pending.resolve(message.result);
    }
  }

  _write(message) {
    if (this.exited || !this.child || !this.child.stdin.writable) return false;
    try {
      const payload = Buffer.from(JSON.stringify(message), "utf8");
      this.child.stdin.write(
        Buffer.from(`Content-Length: ${payload.length}\r\n\r\n`, "ascii"));
      this.child.stdin.write(payload);
      return true;
    } catch (error) {
      this.onError(error);
      return false;
    }
  }

  request(method, params, timeoutMs, token) {
    const id = this.nextId++;
    return new Promise((resolve, reject) => {
      const pending = { resolve, reject, timer: undefined };
      if (timeoutMs > 0) {
        pending.timer = setTimeout(() => {
          if (!this.pending.delete(id)) return;
          pending.subscription?.dispose();
          this.notify("$/cancelRequest", { id });
          reject(new Error(`JSON-RPC request '${method}' timed out`));
        }, timeoutMs);
      }
      this.pending.set(id, pending);
      const message = { jsonrpc: "2.0", id, method };
      if (params !== undefined) message.params = params;
      if (!this._write(message)) {
        this.pending.delete(id);
        if (pending.timer) clearTimeout(pending.timer);
        reject(new Error("language server stdin is unavailable"));
      } else if (token) {
        const cancel = () => {
          if (!this.pending.delete(id)) return;
          if (pending.timer) clearTimeout(pending.timer);
          pending.subscription?.dispose();
          this.notify("$/cancelRequest", { id });
          reject(Object.assign(new Error("Request cancelled"), { code: -32800 }));
        };
        if (token.isCancellationRequested) cancel();
        else pending.subscription = token.onCancellationRequested(cancel);
      }
    });
  }

  notify(method, params) {
    const message = { jsonrpc: "2.0", method };
    if (params !== undefined) message.params = params;
    return this._write(message);
  }

  async close(timeoutMs) {
    if (!this.child || this.exited) return;
    this.stopping = true;
    await new Promise(resolve => {
      let finished = false;
      const finish = () => {
        if (finished) return;
        finished = true;
        clearTimeout(timer);
        resolve();
      };
      const timer = setTimeout(() => {
        try { this.child.kill(); } catch (_error) {}
      }, timeoutMs || 800);
      this.child.once("close", finish);
      try { this.child.stdin.end(); } catch (_error) { this.child.kill(); }
    });
  }
}


module.exports = { JsonRpcConnection };
