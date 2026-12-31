"use strict";
const assert = require("assert");
const fs = require("fs");
const vscode = require("vscode");

async function until(read, label) {
  const deadline = Date.now() + 90000;
  while (Date.now() < deadline) {
    const value = await read();
    if (value) return value;
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  throw new Error("timeout: " + label);
}

exports.run = async function () {
  const report = { ok: false };
  const traces = [];
  let tracker;
  try {
    const extension = vscode.extensions.getExtension("meo-lang.meo");
    assert(extension);
    await extension.activate();
    const uri = vscode.Uri.file(process.env.MEOW_TEST_SOURCE);
    await vscode.window.showTextDocument(await vscode.workspace.openTextDocument(uri));
    const symbols = await until(async () => {
      const found = await vscode.commands.executeCommand("vscode.executeDocumentSymbolProvider", uri);
      return found?.some(symbol => symbol.name.includes("main")) && found;
    }, "original-source language service");
    report.symbols = symbols.map(symbol => symbol.name);
    assert((await vscode.commands.getCommands()).includes("meow.command"));
    tracker = vscode.debug.registerDebugAdapterTrackerFactory("meo", {
      createDebugAdapterTracker() { return { onDidSendMessage(message) { traces.push(message); } }; },
    });
    vscode.debug.addBreakpoints([new vscode.SourceBreakpoint(new vscode.Location(uri, new vscode.Position(5, 0)))]);
    assert(await vscode.debug.startDebugging(vscode.workspace.workspaceFolders[0], {
      type: "meo", request: "launch", name: "Meow installed acceptance",
      projectRoot: process.env.MEOW_TEST_PROJECT, sourceFile: uri.fsPath,
      program: uri.fsPath, cwd: process.env.MEOW_TEST_PROJECT,
    }));
    const stopped = await until(() => traces.find(message => message.event === "stopped"), "breakpoint");
    const session = vscode.debug.activeDebugSession;
    assert(session);
    const stack = await session.customRequest("stackTrace", { threadId: stopped.body.threadId });
    assert.strictEqual(stack.stackFrames[0].source.path.toLowerCase(), uri.fsPath.toLowerCase());
    const value = await session.customRequest("evaluate", { frameId: stack.stackFrames[0].id, expression: "v_value", context: "watch" });
    assert(value.result.includes("42"));
    report.watch = value.result;
    await session.customRequest("continue", { threadId: stopped.body.threadId });
    await until(() => traces.find(message => message.event === "terminated"), "debug termination");
    report.ok = true;
  } catch (error) {
    report.error = error.stack || String(error);
    throw error;
  } finally {
    tracker?.dispose();
    report.trace = traces.map(message => ({ event: message.event, command: message.command, success: message.success }));
    fs.writeFileSync(process.env.MEOW_TEST_REPORT, JSON.stringify(report, null, 2));
  }
};
