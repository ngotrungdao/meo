"use strict";

const assert = require("assert");
const fs = require("fs");
const path = require("path");
const vscode = require("vscode");


function waitFor(register, predicate, timeout, label) {
  return new Promise((resolve, reject) => {
    let timer;
    let subscription;
    const finish = value => {
      clearTimeout(timer);
      if (subscription) subscription.dispose();
      resolve(value);
    };
    subscription = register(value => {
      if (predicate(value)) finish(value);
    });
    timer = setTimeout(() => {
      if (subscription) subscription.dispose();
      reject(new Error("timed out waiting for " + label));
    }, timeout);
  });
}


function writeReport(reportPath, value) {
  if (reportPath) fs.writeFileSync(reportPath,
    JSON.stringify(value, null, 2) + "\n", "utf8");
}

function summarize(message) {
  const result = { type: message.type, seq: message.seq };
  for (const key of ["command", "event", "request_seq", "success", "message"]) {
    if (message[key] !== undefined) result[key] = message[key];
  }
  const body = message.body;
  if (body && typeof body === "object") {
    for (const key of ["reason", "text", "category", "description"]) {
      if (typeof body[key] === "string")
        result[key] = body[key].slice(0, 240);
    }
    if (typeof body.output === "string")
      result.output = body.output.slice(0, 240);
    if (Array.isArray(body.breakpoints))
      result.breakpoints = body.breakpoints.map(item => ({
        id: item.id, verified: item.verified, line: item.line,
        message: item.message,
      }));
    if (Array.isArray(body.stackFrames)) {
      result.frames = body.stackFrames.slice(0, 3).map(item => ({
        name: item.name, line: item.line, source: item.source && item.source.path,
      }));
    }
  }
  return result;
}


async function run() {
  const reportPath = process.env.MEO_EXTENSION_HOST_REPORT;
  const compiler = process.env.MEO_TEST_COMPILER;
  const project = process.env.MEO_TEST_PROJECT;
  const source = process.env.MEO_TEST_SOURCE;
  const breakpointLine = Number(process.env.MEO_TEST_BREAKPOINT_LINE);
  const report = { ok: false };
  const stage = (name, extra) => {
    Object.assign(report, { stage: name }, extra || {});
    writeReport(reportPath, report);
  };
  try {
    assert.ok(compiler && project && source && breakpointLine > 0,
      "extension host test environment is incomplete");
    const extension = vscode.extensions.getExtension("meo-lang.meo");
    assert.ok(extension, "installed Meo extension was not discovered");
    report.extension = extension.id;
    await extension.activate();
    stage("extension-activated", { extension: extension.id });

    const languageIds = await vscode.languages.getLanguages();
    assert.ok(languageIds.includes("meo"), "Meo language was not registered");
    report.language = "meo";
    const commands = await vscode.commands.getCommands(true);
    for (const id of ["meo.createProject", "meo.build", "meo.run", "meo.debug"]) {
      assert.ok(commands.includes(id), "missing command " + id);
    }
    report.commands = true;
    stage("commands-and-languages-verified");

    await vscode.workspace.getConfiguration("meo").update(
      "compilerPath", compiler, vscode.ConfigurationTarget.Global);
    const document = await vscode.workspace.openTextDocument(
      vscode.Uri.file(source));
    await vscode.window.showTextDocument(document, { preview: false });
    report.activeEditor = vscode.window.activeTextEditor
      ? vscode.window.activeTextEditor.document.uri.fsPath : null;
    report.compilerPath = vscode.workspace.getConfiguration("meo")
      .get("compilerPath");

    const breakpoint = new vscode.SourceBreakpoint(
      new vscode.Location(vscode.Uri.file(source),
        new vscode.Position(breakpointLine - 1, 0)), true);
    vscode.debug.addBreakpoints([breakpoint]);
    report.breakpointLine = breakpointLine;
    stage("breakpoint-set");

    const trace = [];
    report.trace = trace;
    let resolveStopped;
    let stopTimer;
    const stoppedPromise = new Promise((resolve, reject) => {
      stopTimer = setTimeout(() => reject(
        new Error("timed out waiting for meo stopped event")), 90000);
      resolveStopped = body => {
        clearTimeout(stopTimer);
        resolve(body);
      };
    });
    const tracker = vscode.debug.registerDebugAdapterTrackerFactory("meo", {
      createDebugAdapterTracker(session) {
        return {
          onWillReceiveMessage(message) {
            trace.push({ direction: "client", ...summarize(message) });
          },
          onDidSendMessage(message) {
            trace.push({ direction: "adapter", ...summarize(message) });
            if (message.type === "event" && message.event === "stopped" &&
                message.body && typeof message.body.threadId === "number")
              resolveStopped(message.body);
          },
          onError(error) {
            trace.push({ error: String(error) });
          },
          onExit(code, signal) {
            trace.push({ exit: { code, signal } });
          },
        };
      },
    });
    const terminationWatcher = vscode.debug.onDidTerminateDebugSession(
      session => {
        report.terminationEvent = {
          type: session.type, name: session.name,
        };
        writeReport(reportPath, report);
      });

    const terminatePromise = waitFor(
      listener => vscode.debug.onDidTerminateDebugSession(listener),
      session => session.type === "meo",
      60000, "meo debug session termination");

    const startedAt = Date.now();
    const sessionStartPromise = waitFor(
      listener => vscode.debug.onDidStartDebugSession(listener),
      session => session.type === "meo",
      10000, "meo debug session start");
    stage("starting-debug");
    await vscode.commands.executeCommand("meo.debug");
    report.started = true;
    report.activeDebugSession = vscode.debug.activeDebugSession
      ? vscode.debug.activeDebugSession.type : null;
    try {
      const startedSession = await sessionStartPromise;
      report.startedSession = startedSession.name;
    } catch (error) {
      report.sessionStartError = error && error.message
        ? error.message : String(error);
    }
    stage("debug-command-returned");
    const stoppedBody = await stoppedPromise;
    report.stopped = stoppedBody;
    const session = vscode.debug.activeDebugSession;
    assert.ok(session && session.type === "meo", "no active Meo debug session");
    const traceResponse = await session.customRequest("stackTrace", {
      threadId: stoppedBody.threadId, startFrame: 0, levels: 20,
    });
    const item = traceResponse.stackFrames && traceResponse.stackFrames[0];
    assert.ok(item, "stopped event has no source frame");
    report.durationMs = Date.now() - startedAt;
    assert.ok(item.source && item.source.path,
      "stopped frame has no source path");
    const actualSource = path.resolve(item.source.path);
    const expectedSource = path.resolve(source);
    assert.strictEqual(process.platform === "win32"
      ? actualSource.toLowerCase() : actualSource,
    process.platform === "win32" ? expectedSource.toLowerCase() : expectedSource,
    "stopped frame is not in the Meo source file");
    assert.strictEqual(item.line, breakpointLine,
      "stopped frame line is not the editor breakpoint line");
    assert.ok(item.name.startsWith("editor_host."),
      "stopped frame is not a Meo frame: " + item.name);
    report.stoppedFrame = {
      name: item.name, line: item.line, source: item.source.path,
    };
    report.paused = true;
    stage("stopped-at-source-breakpoint", { stoppedFrame: report.stoppedFrame });

    const evaluated = await session.customRequest("evaluate", {
      expression: "v_input", frameId: item.id, context: "hover",
    });
    assert.strictEqual(evaluated.result, "1",
      "debug hover did not read the paused value");
    assert.strictEqual(evaluated.type, "int64",
      "debug hover did not present the Meo type");
    report.hover = { expression: "v_input", result: evaluated.result,
      type: evaluated.type };

    await session.customRequest("continue", { threadId: stoppedBody.threadId });
    await terminatePromise;
    report.terminated = true;
    stage("continued-and-terminated", { terminated: true });
    vscode.debug.removeBreakpoints([breakpoint]);
    tracker.dispose();
    terminationWatcher.dispose();
    report.ok = true;
    writeReport(reportPath, report);
  } catch (error) {
    report.error = error && error.stack ? error.stack : String(error);
    writeReport(reportPath, report);
    throw error;
  }
}


exports.run = run;
