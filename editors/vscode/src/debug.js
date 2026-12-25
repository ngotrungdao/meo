"use strict";

const path = require("path");
const {
  activeProject,
  compilerAvailable,
  findProjectRoot,
  getCompilerPath,
} = require("./project");
const { reportFailure } = require("./feedback");
const { findLldbDap } = require("./lldb");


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
  if (!findLldbDap(compiler, root)) {
    reportDebugPreflight(vscode, channel,
      "Meo: LLDB DAP not found. Install lldb-dap or set MEO_LLDB_DAP, then retry.",
      ["Show Output"]);
    return false;
  }
  return true;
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
      const compiler = getCompilerPath(vscode);
      if (!checkCompilerAndLldb(vscode, channel, compiler, root)) return undefined;
      return { ...config, projectRoot: root };
    },
  };
  const disposable = vscode.debug.registerDebugConfigurationProvider("meo", provider);
  if (disposable) context.subscriptions.push(disposable);
  const factory = {
    createDebugAdapterDescriptor(session) {
      const config = session.configuration || {};
      const root = config.projectRoot;
      if (!root) return undefined;
      const compiler = getCompilerPath(vscode);
      if (!checkCompilerAndLldb(vscode, channel, compiler, root)) return undefined;
      return new vscode.DebugAdapterExecutable(compiler, ["debug", "--dap"],
        { cwd: root });
    },
  };
  const adapter = vscode.debug.registerDebugAdapterDescriptorFactory("meo", factory);
  if (adapter) context.subscriptions.push(adapter);
}


module.exports = { registerDebug, makeDebugConfiguration };
