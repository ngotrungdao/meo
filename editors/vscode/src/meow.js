"use strict";
const fs = require("fs");
const path = require("path");
const { execFile } = require("child_process");

function isMeow(root) { return Boolean(root && fs.existsSync(path.join(root, "meow.toml"))); }
function executable(vscode, root, fallback) {
  if (!isMeow(root)) return fallback;
  const value = vscode.workspace.getConfiguration("meow").get("executablePath", "meow");
  if (typeof value !== "string" || !value.trim() || value.includes("\0")) throw new Error("Configure meow.executablePath.");
  return value.trim();
}
function describe(command, root) {
  return new Promise((resolve, reject) => execFile(command, ["project", "--json"], {
    cwd: root, windowsHide: true, timeout: 30000, maxBuffer: 1048576,
  }, (error, stdout, stderr) => {
    if (error) return reject(new Error(stderr.trim() || error.message));
    try {
      const data = JSON.parse(stdout);
      if (data.schema !== 1 || !path.isAbsolute(data.backendRoot) ||
          !path.isAbsolute(data.compiler) || path.resolve(data.projectRoot) !== path.resolve(root))
        throw new Error("Invalid Meow project response");
      resolve(data);
    } catch (failure) { reject(failure); }
  }));
}
function register(context, vscode, channel) {
  const { activeProject, resolveCompilerPath, saveProject } = require("./project");
  const run = async () => {
    const project = activeProject(vscode);
    if (!project || !isMeow(project.root)) return vscode.window.showErrorMessage("Open a Meow project first.");
    const command = resolveCompilerPath(executable(vscode, project.root), project.root);
    if (!command) return vscode.window.showErrorMessage("Configure meow.executablePath.");
    const data = await new Promise((resolve, reject) => execFile(command, ["commands", "--json"], {
      cwd: project.root, windowsHide: true, timeout: 10000, maxBuffer: 1048576,
    }, (error, stdout, stderr) => {
      if (error) return reject(new Error(stderr || error.message));
      try { const result = JSON.parse(stdout); if (result.schema !== 1 || !Array.isArray(result.commands)) throw new Error("Invalid Meow discovery"); resolve(result); }
      catch (failure) { reject(failure); }
    }));
    const selected = await vscode.window.showQuickPick(data.commands.map(item => ({
      label: item.name, description: item.summary,
    })), { placeHolder: "Meow command (from installed metadata)" });
    if (!selected) return;
    if (selected.label === "debug") return vscode.commands.executeCommand("meo.debug");
    const text = await vscode.window.showInputBox({ prompt: "Arguments as a JSON array of strings", value: "[]" });
    if (text === undefined) return;
    const args = JSON.parse(text);
    if (!Array.isArray(args) || !args.every(value => typeof value === "string" && !value.includes("\0"))) throw new Error("Arguments must be strings without NUL.");
    if (!await saveProject(vscode, project.root)) return;
    const terminal = vscode.window.createTerminal({ name: "Meow " + selected.label, cwd: project.root,
      shellPath: command, shellArgs: [...selected.label.split(" "), ...args], isTransient: true });
    terminal.show();
  };
  context.subscriptions.push(vscode.commands.registerCommand("meow.command", () => run().catch(error => {
    channel.appendLine(error.message); vscode.window.showErrorMessage("Meow: " + error.message);
  })));
}
module.exports = { isMeow, executable, describe, register };
