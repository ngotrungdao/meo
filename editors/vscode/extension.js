"use strict";

function activate(context, vscodeOverride) {
  const vscode = vscodeOverride || require("vscode");
  const channel = require("./src/commands").registerCommands(context, vscode);
  require("./src/debug").registerDebug(context, vscode, channel);
  require("./src/lsp/client").registerLsp(context, vscode, channel);
}

function deactivate() {
}

module.exports = { activate, deactivate };
