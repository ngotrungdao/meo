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


function pathDirectories() {
  return (process.env.PATH || "").split(path.delimiter).filter(Boolean);
}


function findOnPath(names) {
  for (const directory of pathDirectories()) {
    for (const name of names) {
      const candidate = path.join(directory, name);
      if (existsExecutable(candidate)) return candidate;
    }
  }
  return undefined;
}


function findLldbDap(compiler, root) {
  const override = process.env.MEO_LLDB_DAP;
  if (override && override.trim()) {
    return existsExecutable(override.trim()) ? override.trim() : undefined;
  }
  if (process.platform === "win32") {
    const executable = resolveCompilerPath(compiler, root);
    if (executable) {
      for (const leaf of ["llvm\\bin\\lldb-dap.exe", "lldb-dap.exe"]) {
        const candidate = path.join(path.dirname(executable), leaf);
        if (existsExecutable(candidate)) return candidate;
      }
    }
    return findOnPath(["lldb-dap.exe"]);
  }
  const names = ["lldb-dap", "lldb-dap-21", "lldb-dap-20",
    "lldb-dap-19", "lldb-dap-18"];
  const found = findOnPath(names);
  if (found || process.platform !== "darwin") return found;
  try {
    const result = childProcess.spawnSync("/usr/bin/xcrun",
      ["--find", "lldb-dap"], { encoding: "utf8" });
    const candidate = (result.stdout || "").trim();
    return result.status === 0 && candidate && existsExecutable(candidate)
      ? candidate : undefined;
  } catch (_error) {
    return undefined;
  }
}


module.exports = { findLldbDap };
