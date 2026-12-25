"use strict";


function handleFailureAction(vscode, channel, action) {
  if (action === "Show Output") {
    channel.show(true);
  } else if (action === "Open Settings" && vscode.commands) {
    vscode.commands.executeCommand("workbench.action.openSettings",
      "meo.compilerPath");
  } else if (action === "Create CLI Project" && vscode.commands) {
    vscode.commands.executeCommand("meo.createProject");
  }
}


function reportFailure(vscode, channel, message, actions) {
  const offered = actions || ["Show Output"];
  channel.appendLine(message);
  channel.show(true);
  if (!vscode.window || typeof vscode.window.showErrorMessage !== "function")
    return;
  const choice = vscode.window.showErrorMessage(message, ...offered);
  if (choice && typeof choice.then === "function") {
    choice.then(action => {
      if (action) handleFailureAction(vscode, channel, action);
    }, () => {});
  }
}


function firstDiagnosticLine(text) {
  if (!text) return "";
  for (const raw of String(text).split(/\r?\n/u)) {
    const line = raw.trim();
    if (!line) continue;
    return line.length > 260 ? line.slice(0, 257) + "..." : line;
  }
  return "";
}


module.exports = { reportFailure, firstDiagnosticLine };
