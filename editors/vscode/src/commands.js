"use strict";

const childProcess = require("child_process");
const path = require("path");
const {
  activeProject,
  resolveCompilerPath,
  saveProject,
  programArgs,
  compilerAvailable,
  getCompilerPath,
  getProjectCommand,
} = require("./project");
const { makeDebugConfiguration } = require("./debug");
const { reportFailure, firstDiagnosticLine } = require("./feedback");
const { findLldbDap } = require("./lldb");


function displayCommand(compiler, args) {
  return [compiler, ...args].map(value =>
    /[\s"]/u.test(value) ? JSON.stringify(value) : value).join(" ");
}


function runCompiler(vscode, channel, compiler, args, cwd, token) {
  return new Promise(resolve => {
    channel.appendLine("> " + displayCommand(compiler, args));
    if (token?.isCancellationRequested) return resolve({ cancelled: true });
    let child;
    try {
      child = childProcess.spawn(compiler, args, {
        cwd,
        windowsHide: true,
        detached: process.platform !== "win32",
        stdio: ["ignore", "pipe", "pipe"],
      });
    } catch (error) {
      resolve({ error });
      return;
    }
    let cancellation;
    const cancel = () => {
      if (cancellation) return;
      if (!child.pid || child.exitCode !== null || child.signalCode !== null) return;
      if (process.platform === "win32") {
        const tool = path.join(process.env.SystemRoot, "System32", "taskkill.exe");
        cancellation = new Promise(done => {
          childProcess.execFile(tool, ["/PID", String(child.pid), "/T", "/F"],
            { windowsHide: true }, error => done(!error));
        });
      } else {
        try {
          process.kill(-child.pid, "SIGKILL");
          cancellation = Promise.resolve(true);
        } catch (error) { channel.appendLine(error.message); }
      }
    };
    const listener = token?.onCancellationRequested(cancel);
    let settled = false;
    const finish = async result => {
      if (settled) return;
      settled = true;
      listener?.dispose();
      result.cancelled = cancellation ? await cancellation : false;
      resolve(result);
    };
    let stderr = "";
    child.stdout.setEncoding("utf8").on("data", chunk => channel.append(chunk.toString()));
    child.stderr.setEncoding("utf8").on("data", chunk => {
      const text = chunk.toString();
      channel.append(text);
      stderr = (stderr + text).slice(0, 65536);
    });
    child.on("error", error => finish({ error }));
    child.on("close", (code, signal) => finish({ code, signal, stderr }));
  });
}


function reportResult(vscode, channel, label, compiler, result) {
  channel.appendLine("");
  if (result.cancelled) {
    channel.appendLine("Meo " + label + " cancelled.");
    return false;
  }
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


function publishProblems(vscode, collection, root, result) {
  if (!collection) return;
  const problems = [];
  if (!result.cancelled) {
    for (const line of (result.stderr || "").split(/\r?\n/u)) {
      const match = /^(.+?\.meo):(\d+):(?:(\d+):)?\s*(.+)$/u.exec(line);
      if (!match) continue;
      const uri = vscode.Uri.file(path.resolve(root, match[1]));
      const row = Math.max(0, Number(match[2]) - 1);
      const column = Math.max(0, Number(match[3] || 1) - 1);
      const range = new vscode.Range(row, column, row, match[3] ? column + 1 : 2147483647);
      const diagnostic = new vscode.Diagnostic(range, match[4], vscode.DiagnosticSeverity.Error);
      diagnostic.source = "Meo CLI";
      problems.push([uri, [diagnostic]]);
    }
  }
  collection.clear();
  collection.set(problems);
}

async function projectCommand(vscode, channel, args, label, problems) {
  const project = activeProject(vscode);
  if (!project) {
    reportFailure(vscode, channel,
      "Meo: open a .meo file inside a project containing meo.toml first.",
      ["Create CLI Project", "Show Output"]);
    return false;
  }
  const root = project.root;
  const compiler = resolveCompilerPath(getProjectCommand(vscode, root), root);
  if (!compiler) {
    reportFailure(vscode, channel, "Meo: cannot find compiler " + getCompilerPath(vscode),
      ["Open Settings", "Show Output"]);
    return false;
  }
  if (!await saveProject(vscode, root)) return false;
  if (label === "run") {
    const values = programArgs(vscode, root);
    if (!values) return false;
    const terminal = vscode.window.createTerminal({
      name: "Meo Run", cwd: root, shellPath: compiler, shellArgs: [...args, ...values],
      isTransient: true,
    });
    terminal.show();
    return true;
  }
  channel.show(true);
  const task = (_, token) => runCompiler(vscode, channel, compiler, args, root, token);
  const result = await vscode.window.withProgress({
    location: vscode.ProgressLocation.Notification, title: "Meo " + label, cancellable: true,
  }, task);
  publishProblems(vscode, problems, root, result);
  return reportResult(vscode, channel, label, compiler, result);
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
  const compiler = getProjectCommand(vscode, project.root);
  if (!compilerAvailable(compiler, project.root)) {
    reportFailure(vscode, channel,
      `Meo: cannot find compiler '${compiler}'. Install it or set meo.compilerPath.`,
      ["Open Settings", "Show Output"]);
    return;
  }
  if (!await saveProject(vscode, project.root)) return false;
  if (!findLldbDap(compiler, project.root, channel)) {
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
  const collections = new Map();
  if (vscode.workspace.onDidChangeTextDocument) {
    context.subscriptions.push(vscode.workspace.onDidChangeTextDocument(({ document }) => {
      for (const collection of collections.values()) collection.delete(document.uri);
    }));
  }
  context.subscriptions.push({ dispose() {
    for (const collection of collections.values()) collection.dispose();
    collections.clear();
  } });
  let busy = false;
  const execute = async label => {
    if (busy) {
      vscode.window.showErrorMessage("A Meo command is already running.");
      return false;
    }
    busy = true;
    try {
      const root = activeProject(vscode)?.root;
      if (root && vscode.languages && label !== "run") {
        if (!collections.has(root))
          collections.set(root, vscode.languages.createDiagnosticCollection("Meo CLI " + root));
      }
      return await projectCommand(vscode, channel, [label], label, collections.get(root));
    } finally {
      busy = false;
    }
  };
  const handlers = {
    "meo.check": () => execute("check"),
    "meo.test": () => execute("test"),
    "meo.createProject": () => createProject(vscode, channel),
    "meo.build": () => execute("build"),
    "meo.run": () => execute("run"),
    "meo.debug": () => debugProject(vscode, channel),
  };
  for (const [command, handler] of Object.entries(handlers)) {
    const disposable = vscode.commands.registerCommand(command, handler);
    if (disposable) context.subscriptions.push(disposable);
  }
  return channel;
}


module.exports = { registerCommands, runCompiler, reportResult };
