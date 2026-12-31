"use strict";

let manager;

function activate(context, vscodeOverride) {
  const vscode = vscodeOverride || require("vscode");
  const channel = require("./src/commands").registerCommands(context, vscode);
  require("./src/meow").register(context, vscode, channel);
  require("./src/debug").registerDebug(context, vscode, channel);
  manager = require("./src/lsp/client").registerLsp(context, vscode, channel);
  return { tests: require("./src/tests").registerTests(context, vscode, channel) };
}

function deactivate() {
  return manager?.dispose();
}

module.exports = { activate, deactivate };
