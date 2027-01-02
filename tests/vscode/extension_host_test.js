"use strict";

const assert = require("assert");
const fs = require("fs");
const path = require("path");
const vscode = require("vscode");
const { spawnSync } = require("child_process");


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
    const api = await extension.activate();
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
    await vscode.workspace.getConfiguration("meo").update(
      "debugTasks", true, vscode.ConfigurationTarget.Global);
    await vscode.workspace.getConfiguration("meo").update(
      "programArgs", ["two words", "B\u00ecnh", ""], vscode.ConfigurationTarget.Global);
    const document = await vscode.workspace.openTextDocument(
      vscode.Uri.file(source));
    await vscode.window.showTextDocument(document, { preview: false });
    report.activeEditor = vscode.window.activeTextEditor
      ? vscode.window.activeTextEditor.document.uri.fsPath : null;
    report.compilerPath = vscode.workspace.getConfiguration("meo")
      .get("compilerPath");

    // Publish both profiles, then exercise failure through VS Code's actual
    // debug adapter factory. The ordinary session below is the repair run.
    const originalProgram = document.getText();
    assert.ok(await vscode.commands.executeCommand("meo.build"));
    const debugBuild = spawnSync(compiler, ["build", "--debug"],
      { cwd: project, windowsHide: true, encoding: "utf8" });
    assert.strictEqual(debugBuild.status, 0, debugBuild.stderr);
    const executable = process.platform === "win32" ? "editor_host.exe" : "editor_host";
    const preserved = [path.join(project, "build", executable),
      path.join(project, "build", "debug", executable),
      path.join(project, "build", "debug", "editor_host.meodbg.json")]
      .map(file => [file, fs.readFileSync(file)]);
    const marker = path.join(project, "launched.txt");
    for (const body of ["void main(){own NativeBuffer bOwner=new NativeBuffer(8);bOwner.resize();}",
      "class Item {} void main(){own Item i=new Item();weak Item iView=&i;string s=`${iView}`;}",
      "enum Color : uint8 { Red, Blue } void main(){Color.count(1);}",
      "flags Access : uint8 { Read, Write } void main(){Access aValue=Access.Read;aValue.has(true);}",
      "alias F = int64 Function(); void main(){own F fOwner=(){};}",
      "import std.net; class Server {static own Map<int64, embed net.TcpStream> peers=new Map<int64, embed net.TcpStream>();} void main(){own NativeBuffer bOwner=new NativeBuffer(8);Server.peers[1]?.readAsync(bOwner,false,1,1);}"]) {
      const edit = new vscode.WorkspaceEdit();
      edit.replace(document.uri, new vscode.Range(0, 0, document.lineCount, 0),
        "module editor_host;\n" + body + "\n");
      assert.ok(await vscode.workspace.applyEdit(edit));
      assert.ok(await document.save());
      const targetStops = [];
      const rejectTracker = vscode.debug.registerDebugAdapterTrackerFactory("meo", {
        createDebugAdapterTracker() { return {
          onDidSendMessage(message) { if (message.event === "stopped") targetStops.push(message); },
        }; },
      });
      try {
        try {
          await vscode.debug.startDebugging(undefined, {type: "meo", request: "launch",
            name: "Meo invalid source", projectRoot: project, sourceFile: source, cwd: project});
        } catch (error) {
          (report.invalidLaunchErrors ||= []).push(String(error));
        }
        for (let attempt = 0; vscode.debug.activeDebugSession?.type === "meo" && attempt < 100; attempt++)
          await new Promise(resolve => setTimeout(resolve, 100));
        assert.notStrictEqual(vscode.debug.activeDebugSession?.type, "meo");
        assert.strictEqual(targetStops.length, 0, "invalid source reached a target stop");
        assert.ok(!fs.existsSync(marker), "invalid source executed the prior image");
        for (const [file, bytes] of preserved)
          assert.ok(fs.readFileSync(file).equals(bytes), "invalid launch replaced " + file);
      } finally { rejectTracker.dispose(); }
    }
    const repair = new vscode.WorkspaceEdit();
    repair.replace(document.uri, new vscode.Range(0, 0, document.lineCount, 0),
      originalProgram + "\n// Phase 42 repaired source\n");
    assert.ok(await vscode.workspace.applyEdit(repair));
    assert.ok(await document.save());
    report.sourceContracts = 6;
    stage("invalid-launches-preserved-and-repaired");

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
    const nextStop = () => new Promise((resolve, reject) => {
      stopTimer = setTimeout(() => reject(
        new Error("timed out waiting for meo stopped event")), 90000);
      resolveStopped = body => {
        clearTimeout(stopTimer);
        resolve(body);
      };
    });
    const stoppedPromise = nextStop();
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
      expression: "inputValue", frameId: item.id, context: "hover",
    });
    assert.strictEqual(evaluated.result, "1",
      "debug hover did not read the paused value");
    assert.strictEqual(evaluated.type, "int64",
      "debug hover did not present the Meo type");
    report.hover = { expression: "inputValue", result: evaluated.result,
      type: evaluated.type };

    const { scopes } = await session.customRequest("scopes", { frameId: item.id });
    const tasks = scopes.find(scope => scope.name === "Meo tasks");
    assert.ok(tasks, "missing logical tasks scope");
    const expand = async node => (await session.customRequest("variables", {
      variablesReference: node.variablesReference,
    })).variables;
    const taskRows = await expand(tasks);
    const parked = taskRows.find(task => task.value.includes("ready"));
    assert.ok(parked, JSON.stringify(taskRows));
    const taskFrames = await expand(parked);
    const samples = await expand(taskFrames[0]);
    assert.ok(samples.some(v => v.name === "waitingValue" && v.value === "17"),
      JSON.stringify(samples));
    for (const [name, role] of [["parked", "strong"], ["parkedView", "weak"]]) {
      const badge = samples.find(v => v.name === name);
      assert.strictEqual(badge?.meoOwnership, role, JSON.stringify(samples));
      const fields = await expand(badge);
      assert.ok(fields.some(v => v.name === "numberValue" && v.value === "57"),
        JSON.stringify(fields));
    }
    const entries = await expand(samples.find(v => v.name === "valuesOwner"));
    const pair = await expand(entries[0]);
    assert.deepStrictEqual(pair.map(v => [v.name, v.value]), [["key", '"parked" [6 bytes]'], ["value", "91"]]);
    report.taskInspection = true;
    const scope = scopes.find(scope => scope.name === "Locals");
    const counts = /([0-9]+) objects, ([0-9]+) weak controls/.exec(scope.meoIsolate);
    assert.ok(counts && Number(counts[1]) > 32 && Number(counts[2]) > 32);
    const early = await session.customRequest("evaluate", {
      expression: "badge?.numberValue", frameId: item.id, context: "watch",
    });
    assert.strictEqual(early.result, "42");
    for (const [expression, expected] of [
      ["display.badges?.[0]?.numberValue", "23"], ["selected?.numberValue", "23"],
      ["direct[0]?.numberValue", "27"], ["other?.numberValue", "27"],
    ]) {
      const value = await session.customRequest("evaluate", {
        expression, frameId: item.id, context: "watch",
      });
      assert.strictEqual(value.result, expected, expression);
    }
    const { variables } = await session.customRequest("variables", {
      variablesReference: scope.variablesReference,
    });
    for (const [expression, expected] of [["labelValue", '"雪" [3 bytes]'], ["sample", /^Sample #\d+ \(strong, root\)$/]]) {
      const local = variables.find(variable => variable.name === expression);
      if (expected instanceof RegExp) assert.match(local.value, expected);
      else assert.strictEqual(local.value, expected);
      await Promise.all(["watch", "hover"].map(async context => {
        const result = await session.customRequest("evaluate", { expression, frameId: item.id, context });
        assert.strictEqual(result.result, local.value);
        assert.strictEqual(result.type, local.type);
      }));
    }
    assert.strictEqual(variables.find(v => v.name === "balance")?.value, "42");
    for (const name of ["mut", "constValue"])
      assert.strictEqual(variables.find(v => v.name === name)?.value, "<unavailable>");
    assert.match(variables.find(v => v.name === "pad33").value, /weak live/);
    const badge = variables.find(variable => variable.name === "badge");
    assert.match(badge.value, /weak live/);
    assert.strictEqual(variables.find(v => v.name === "[isolate]")?.value, scope.meoIsolate);
    for (const context of ["watch", "hover"]) {
      const value = await session.customRequest("evaluate", {
        expression: "badge?.numberValue", frameId: item.id, context,
      });
      assert.strictEqual(value.result, "42");
    }
    stage("inspected-weak-reference");
    const stepped = nextStop();
    await session.customRequest("next", { threadId: stoppedBody.threadId });
    const after = await stepped;
    assert.strictEqual(after.reason, "step");
    const frames = await session.customRequest("stackTrace", {
      threadId: after.threadId, startFrame: 0, levels: 8,
    });
    assert.strictEqual(frames.stackFrames[0].line, breakpointLine + 3);
    assert.strictEqual(frames.stackFrames[0].name, item.name);
    stage("stepped-over-labeled-break");
    await session.customRequest("continue", { threadId: stoppedBody.threadId });
    await terminatePromise;
    report.terminated = true;
    stage("continued-and-terminated", { terminated: true });
    vscode.debug.removeBreakpoints([breakpoint]);
    tracker.dispose();
    terminationWatcher.dispose();
    stage("test-explorer");
    const { controller, runProfile, debugProfile } = api.tests;
    const getGroup = () => controller.items.get(vscode.Uri.file(project).toString())
      ?.children.get("editor_host_test");
    const until = async predicate => {
      for (let n = 0; n < 150; ++n) {
        if (predicate()) return;
        await new Promise(resolve => setTimeout(resolve, 100));
      }
      const errors = [];
      controller.items.forEach(item => errors.push([item.id, item.error]));
      throw new Error("Missing Test Explorer update " + JSON.stringify(errors));
    };
    await controller.refreshHandler();
    await until(() => getGroup()?.children.size === 2);
    stage("test-explorer-edits");
    const testSource = getGroup().children.get("test_pass").uri;
    const testDoc = await vscode.workspace.openTextDocument(testSource);
    const edit = new vscode.WorkspaceEdit();
    const range = getGroup().children.get("test_pass").range;
    assert.strictEqual(testDoc.getText(range), "test_pass");
    edit.replace(testSource, range, "test_edited");
    assert.ok(await vscode.workspace.applyEdit(edit));
    await until(() => getGroup()?.children.get("test_edited"));
    assert.ok(!fs.readFileSync(testSource.fsPath, "utf8").includes("test_edited"));
    const revert = new vscode.WorkspaceEdit();
    revert.replace(testSource, getGroup().children.get("test_edited").range, "test_pass");
    assert.ok(await vscode.workspace.applyEdit(revert));
    await testDoc.save();
    await until(() => getGroup()?.children.get("test_pass"));
    const perform = async (profile, item, cancel = false, exclude) => {
      const source = new vscode.CancellationTokenSource();
      try {
        if (cancel) source.cancel();
        const request = new vscode.TestRunRequest([item], exclude, profile);
        const results = await profile.runHandler(request, source.token);
        return Array.from(results.values()).sort();
      } finally { source.dispose(); }
    };
    stage("test-explorer-run");
    assert.deepStrictEqual(await perform(runProfile, getGroup()), ["failed", "passed"]);
    assert.deepStrictEqual(await perform(runProfile, getGroup(), false, [getGroup().children.get("test_false")]),
      ["passed"]);
    assert.deepStrictEqual(await perform(runProfile, getGroup(), true), ["cancelled", "cancelled"]);
    const chosen = getGroup().children.get("test_pass");
    assert.deepStrictEqual(await perform(runProfile, chosen), ["passed"]);
    stage("test-explorer-debug");
    report.testTrace = [];
    const probe = vscode.debug.registerDebugAdapterTrackerFactory("meo", {
      createDebugAdapterTracker(session) {
        report.testConfig = session.configuration.meoTest;
        return {
          onDidSendMessage(message) {
            if (message.event || !message.success)
              report.testTrace.push([message.event, message.body?.exitCode, message.message, message.body?.output]);
          },
          onError(error) { report.testTrace.push(String(error)); },
          onExit(code) { report.testTrace.push(["exit", code]); },
        };
      },
    });
    try { assert.deepStrictEqual(await perform(debugProfile, chosen), ["passed"]); }
    finally { probe.dispose(); }
    assert.strictEqual(report.testConfig, "editor_host_test::test_pass");
    assert.ok(report.testTrace.some(row => row[0] === "exited" && row[1] === 0));
    assert.deepStrictEqual(await perform(debugProfile, getGroup().children.get("test_false")), ["failed"]);
    stage("test-explorer-rename");
    const moved = path.join(path.dirname(testSource.fsPath), "moved.meo");
    fs.renameSync(testSource.fsPath, moved);
    await until(() => getGroup()?.children.get("test_pass")?.uri.fsPath === moved);
    fs.unlinkSync(moved);
    await until(() => !getGroup());
    report.testExplorer = true;
    report.ok = true;
    writeReport(reportPath, report);
  } catch (error) {
    report.error = error && error.stack ? error.stack : String(error);
    writeReport(reportPath, report);
    throw error;
  }
}


exports.run = run;
