"use strict";

const childProcess = require("child_process");
const path = require("path");
const {
  activeProject,
  compilerAvailable,
  getCompilerPath,
} = require("./project");
const { makeDebugConfiguration } = require("./debug");
const { reportFailure, firstDiagnosticLine } = require("./feedback");
const { findLldbDap } = require("./lldb");


function displayCommand(compiler, args) {
  return [compiler, ...args].map(value =>
    /[\s"]/u.test(value) ? JSON.stringify(value) : value).join(" ");
}


function runCompiler(vscode, channel, compiler, args, cwd) {
  return new Promise(resolve => {
    channel.appendLine("> " + displayCommand(compiler, args));
    let child;
    try {
      child = childProcess.spawn(compiler, args, {
        cwd,
        windowsHide: true,
        stdio: ["ignore", "pipe", "pipe"],
      });
    } catch (error) {
      resolve({ error });
      return;
    }
    let settled = false;
    const finish = result => {
      if (settled) return;
      settled = true;
      resolve(result);
    };
    let stderr = "";
    child.stdout.on("data", chunk => channel.append(chunk.toString()));
    child.stderr.on("data", chunk => {
      const text = chunk.toString();
      channel.append(text);
      stderr = (stderr + text).slice(-16384);
    });
    child.on("error", error => finish({ error }));
    child.on("close", (code, signal) => finish({ code, signal, stderr }));
  });
}


function reportResult(vscode, channel, label, compiler, result) {
  channel.appendLine("");
  if (result.error) {
    reportFailure(vscode, channel,
      `Meo: cannot start compiler '${compiler}' (${result.error.message}). ` +
      "Configure meo.compilerPath.", ["Open Settings", "Show Output"]);
    return false;
  }
  if (result.code !== 0) {
    const detail = result.signal ? `signal ${result.signal}` : `exit code ${result.code}`;
    const diagnostic = firstDiagnosticLine(result.stderr);
    if (/unsupported target/iu.test(result.stderr || "")) {
      reportFailure(vscode, channel,
        `Meo ${label} cannot use this target: ${diagnostic || "unsupported target"}`,
        ["Show Output"]);
    } else if (diagnostic) {
      reportFailure(vscode, channel,
        `Meo ${label} failed (${detail}): ${diagnostic}`, ["Show Output"]);
    } else {
      reportFailure(vscode, channel, `Meo ${label} failed (${detail}).`, ["Show Output"]);
    }
    return false;
  }
  channel.appendLine(`Meo ${label} completed successfully.`);
  if (typeof vscode.window.setStatusBarMessage === "function") {
    vscode.window.setStatusBarMessage(`Meo ${label} succeeded`, 4000);
  }
  return true;
}


function projectCommand(vscode, channel, args, label) {
  const project = activeProject(vscode);
  if (!project) {
    reportFailure(vscode, channel,
      "Meo: open a .meo file inside a project containing meo.toml first.",
      ["Create CLI Project", "Show Output"]);
    return Promise.resolve(false);
  }
  channel.show(true);
  const compiler = getCompilerPath(vscode);
  return runCompiler(vscode, channel, compiler, args, project.root)
    .then(result => reportResult(vscode, channel, label, compiler, result));
}


async function createProject(vscode, channel) {
  const name = await vscode.window.showInputBox({
    prompt: "Meo project name",
    validateInput(value) {
      if (!value || value.includes("/") || value.includes("\\")) {
        return "Enter a project name, not a path.";
      }
      return undefined;
    },
  });
  if (!name) return;
  const folders = vscode.workspace.workspaceFolders || [];
  const selected = await vscode.window.showOpenDialog({
    canSelectFiles: false,
    canSelectFolders: true,
    canSelectMany: false,
    defaultUri: folders.length ? folders[0].uri : undefined,
    openLabel: "Create project here",
  });
  if (!selected || !selected.length) return;
  const parent = selected[0].fsPath;
  const compiler = getCompilerPath(vscode);
  channel.show(true);
  const result = await runCompiler(vscode, channel, compiler,
    ["create", "cli", name], parent);
  if (!reportResult(vscode, channel, "create", compiler, result)) return;
  const projectDir = path.join(parent, name);
  const choice = await vscode.window.showInformationMessage(
    `Created Meo project '${name}'.`, "Open Project");
  if (choice === "Open Project" && vscode.commands) {
    await vscode.commands.executeCommand("vscode.openFolder",
      vscode.Uri.file(projectDir), true);
  }
}


async function debugProject(vscode, channel) {
  const project = activeProject(vscode);
  if (!project) {
    reportFailure(vscode, channel,
      "Meo: open a .meo file inside a project containing meo.toml first.",
      ["Create CLI Project", "Show Output"]);
    return;
  }
  if (!vscode.debug || typeof vscode.debug.startDebugging !== "function") {
    reportFailure(vscode, channel, "Meo: this editor does not support debug sessions.",
      ["Show Output"]);
    return;
  }
  const compiler = getCompilerPath(vscode);
  if (!compilerAvailable(compiler, project.root)) {
    reportFailure(vscode, channel,
      `Meo: cannot find compiler '${compiler}'. Install it or set meo.compilerPath.`,
      ["Open Settings", "Show Output"]);
    return;
  }
  if (!findLldbDap(compiler, project.root)) {
    reportFailure(vscode, channel,
      "Meo: LLDB DAP not found. Install lldb-dap or set MEO_LLDB_DAP, then retry.",
      ["Show Output"]);
    return;
  }
  const folder = vscode.workspace.getWorkspaceFolder
    ? vscode.workspace.getWorkspaceFolder(vscode.Uri.file(project.root)) : undefined;
  const started = await vscode.debug.startDebugging(folder,
    makeDebugConfiguration(project.root, project.sourceFile));
  if (!started) {
    reportFailure(vscode, channel, "Meo: could not start the debug session.",
      ["Show Output"]);
  }
}


function registerCommands(context, vscode) {
  const channel = vscode.window.createOutputChannel("Meo");
  context.subscriptions.push(channel);
  const handlers = {
    "meo.createProject": () => createProject(vscode, channel),
    "meo.build": () => projectCommand(vscode, channel, ["build"], "build"),
    "meo.run": () => projectCommand(vscode, channel, ["run"], "run"),
    "meo.debug": () => debugProject(vscode, channel),
  };
  for (const [command, handler] of Object.entries(handlers)) {
    const disposable = vscode.commands.registerCommand(command, handler);
    if (disposable) context.subscriptions.push(disposable);
  }
  return channel;
}


module.exports = { registerCommands, runCompiler, reportResult };
