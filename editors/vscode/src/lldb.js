"use strict";

const childProcess = require("child_process");
const fs = require("fs");
const path = require("path");
const { resolveCompilerPath } = require("./project");


function existsExecutable(candidate) {
  try {
    const stat = fs.statSync(candidate);
    if (!stat.isFile()) return false;
    if (process.platform !== "win32") fs.accessSync(candidate, fs.constants.X_OK);
    return true;
  } catch (_error) {
    return false;
  }
}


// Keep selection in the compiler. In particular, a relative override belongs
// to the project, not to the process that happened to start VS Code.
function findLldbDap(compiler, root, channel) {
  const executable = resolveCompilerPath(compiler, root);
  if (!executable) return undefined;
  const options = { cwd: root, encoding: "utf8", windowsHide: true, timeout: 5000 };
  const query = childProcess.spawnSync(executable, ["debug", "--adapter-path"], options);
  const adapter = (query.stdout || "").replace(/\r?\n$/u, "");
  if (query.status !== 0 || !path.isAbsolute(adapter) || !existsExecutable(adapter)) {
    channel?.appendLine(executable + ": " + (query.stderr?.trim() ||
      query.error?.message || "Update Meo to a compiler supporting debug --adapter-path."));
    return undefined;
  }
  channel?.appendLine("Meo compiler: " + executable + "\nLLDB DAP: " + adapter);
  return adapter;
}

function supportsAdapter(adapter, root) {
  // LLVM 21 accepts the launch switch but omits it from the help listing.
  const help = childProcess.spawnSync(adapter, ["--no-lldbinit", "--help"], {
    cwd: root, encoding: "utf8", windowsHide: true, timeout: 5000,
  });
  return help.status === 0 && /lldb[- ]dap/iu.test(help.stdout + help.stderr);
}

module.exports = { findLldbDap, supportsAdapter };
