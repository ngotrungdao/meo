"use strict";

const path = require("path");
const {
  activeProject,
  saveProject,
  programArgs,
  resolveCompilerPath,
  compilerAvailable,
  findProjectRoot,
  getCompilerPath,
  getProjectCommand,
} = require("./project");
const { reportFailure } = require("./feedback");
const { findLldbDap, supportsAdapter } = require("./lldb");


function makeDebugConfiguration(projectRoot, sourceFile) {
  const file = sourceFile || path.join(projectRoot, "src", "main.meo");
  return {
    type: "meo",
    request: "launch",
    name: "Meo: Debug current project",
    program: file,
    cwd: projectRoot,
    projectRoot,
    sourceFile: file,
  };
}


function resolveProjectRoot(vscode, folder, config) {
  const candidates = [config.projectRoot, config.sourceFile, config.program,
    config.cwd];
  for (const candidate of candidates) {
    if (typeof candidate !== "string" || !candidate ||
        candidate.startsWith("${")) continue;
    const root = findProjectRoot(candidate);
    if (root) return root;
  }
  const project = activeProject(vscode);
  if (project) return project.root;
  if (folder && folder.uri && folder.uri.fsPath) {
    return findProjectRoot(path.join(folder.uri.fsPath, "meo.toml"));
  }
  return undefined;
}


function reportDebugPreflight(vscode, channel, message, actions) {
  if (channel) {
    reportFailure(vscode, channel, message, actions || ["Show Output"]);
  } else {
    vscode.window.showErrorMessage(message);
  }
}


function checkCompilerAndLldb(vscode, channel, compiler, root) {
  if (!compilerAvailable(compiler, root)) {
    reportDebugPreflight(vscode, channel,
      `Meo: cannot find compiler '${compiler}'. Install it or set meo.compilerPath.`,
      ["Open Settings", "Show Output"]);
    return false;
  }
  const adapter = findLldbDap(compiler, root, channel);
  if (!adapter) {
    reportDebugPreflight(vscode, channel,
      "Meo: LLDB DAP not found. Install lldb-dap or set MEO_LLDB_DAP, then retry.",
      ["Show Output"]);
    return false;
  }
  return adapter;
}


function registerDebug(context, vscode, channel) {
  if (!vscode.debug || typeof vscode.DebugAdapterExecutable !== "function")
    return;
  const provider = {
    resolveDebugConfiguration(folder, config) {
      if (!config || (!config.type && !config.request && !config.name)) {
        const project = activeProject(vscode);
        if (!project) {
          reportDebugPreflight(vscode, channel,
            "Meo: open a .meo file inside a project containing meo.toml first.",
            ["Create CLI Project", "Show Output"]);
          return undefined;
        }
        config = makeDebugConfiguration(project.root, project.sourceFile);
      }
      const root = resolveProjectRoot(vscode, folder, config);
      if (!root) {
        reportDebugPreflight(vscode, channel,
          "Meo: cannot find a project containing meo.toml for this launch.",
          ["Create CLI Project", "Show Output"]);
        return undefined;
      }
      const compiler = getProjectCommand(vscode, root);
      if (!checkCompilerAndLldb(vscode, channel, compiler, root)) return undefined;
      if (!programArgs(vscode, root, config.args)) return undefined;
      return saveProject(vscode, root).then(saved =>
        saved ? { ...config, projectRoot: root, cwd: root } : undefined);
    },
  };
  const disposable = vscode.debug.registerDebugConfigurationProvider("meo", provider);
  if (disposable) context.subscriptions.push(disposable);
  const factory = {
    createDebugAdapterDescriptor(session) {
      const config = session.configuration || {};
      const root = config.projectRoot;
      if (!root) return undefined;
      const compiler = getProjectCommand(vscode, root);
      const adapter = checkCompilerAndLldb(vscode, channel, compiler, root);
      if (!adapter) return undefined;
      if (!supportsAdapter(adapter, root)) {
        reportDebugPreflight(vscode, channel,
          "Meo: incompatible LLDB DAP at " + adapter +
          ". Check its runtime libraries and --no-lldbinit support or set MEO_LLDB_DAP.");
        return undefined;
      }
      const args = programArgs(vscode, root, config.args);
      if (!args) return undefined;
      const env = { ...process.env, MEO_LLDB_DAP: adapter };
      if (vscode.workspace.getConfiguration("meo").get("debugTasks", false))
        env.MEO_DEBUG_TASKS = "1";
      return new vscode.DebugAdapterExecutable(resolveCompilerPath(compiler, root),
        ["debug", "--dap", ...(config.meoTest ? ["--test", config.meoTest] : args)],
        { cwd: root, env });
    },
  };
  const adapter = vscode.debug.registerDebugAdapterDescriptorFactory("meo", factory);
  if (adapter) context.subscriptions.push(adapter);
}


module.exports = { registerDebug, makeDebugConfiguration };
