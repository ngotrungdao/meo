"use strict";

const { spawn } = require("child_process");
const fs = require("fs");
const path = require("path");
const readline = require("readline");
const { getCompilerPath, getProjectCommand, resolveCompilerPath, findProjectRoot, saveProject } = require("./project");
const { makeDebugConfiguration } = require("./debug");

// Only the driver writes stdout. Runner output and diagnostics stay on stderr.
function invoke(vscode, root, args, token, onEvent, output, overlays) {
  const compiler = resolveCompilerPath(getProjectCommand(vscode, root), root);
  if (!compiler) throw new Error("Cannot find Meo. Check meo.compilerPath.");
  return new Promise((resolve, reject) => {
    const child = spawn(compiler, ["test", "--json", ...args], { cwd: root, windowsHide: true });
    const lines = readline.createInterface({ input: child.stdout, crlfDelay: Infinity });
    let detail = "", failure, complete;
    function cancel() {
      if (child.stdin.writable) child.stdin.end("cancel\n");
    }
    const subscription = token.onCancellationRequested(cancel);
    child.on("error", error => { failure = error; });
    child.stdin.on("error", error => {
      if (error.code !== "EPIPE") failure = error;
    });
    child.stderr.setEncoding("utf8").on("data", text => {
      detail = (detail + text).slice(-65536);
      output(text);
    });
    lines.on("line", line => {
      if (failure) return;
      try {
        const row = JSON.parse(line);
        if (row.version !== 1 || complete) throw new Error("Unexpected Meo test event");
        if (row.event === "complete") complete = row.status;
        else onEvent(row);
      } catch (error) {
        failure = error;
        cancel();
      }
    });
    child.once("close", code => {
      subscription.dispose();
      lines.close();
      child.stdin.destroy();
      if (token.isCancellationRequested || complete === "cancelled") return resolve("cancelled");
      if (failure) return reject(failure);
      if (!complete || (code !== 0 && complete !== "failed") || (code === 0 && complete !== "ok"))
        return reject(new Error(detail || "Incomplete Meo test report (exit " + code + ")"));
      resolve(complete);
    });
    if (overlays) child.stdin.end(JSON.stringify(overlays));
    else if (token.isCancellationRequested) cancel();
  });
}

function sourceRange(vscode, row, files) {
  const key = vscode.Uri.file(row.path).fsPath;
  let data = files.get(key);
  if (!data) {
    data = fs.readFileSync(row.path);
    files.set(key, data);
  }
  const { begin, end } = row;
  if (!Number.isSafeInteger(begin) || !Number.isSafeInteger(end) || begin < 0 || end > data.length ||
      end <= begin || data.toString("utf8", begin, end) !== row.name)
    throw new Error("Source changed during discovery: " + row.path);
  const prefix = data.toString("utf8", 0, begin).replace(/^\uFEFF/u, "");
  const lines = prefix.split(/\r\n|\r|\n/u);
  const line = lines.length - 1, column = lines[line].length;
  return new vscode.Range(line, column, line, column + row.name.length);
}

let launchId = 0;
async function debugCase(vscode, test, run, token) {
  const config = makeDebugConfiguration(test.root, test.item.uri.fsPath);
  const id = String(++launchId);
  Object.assign(config, { name: "Meo: " + test.selector, meoTest: test.selector,
    meoTestRun: id, args: [] });
  let finish, session, code;
  const terminated = new Promise(resolve => { finish = resolve; });
  const matches = candidate => candidate.type === "meo" && candidate.configuration.meoTestRun === id;
  const stop = () => { if (session) void vscode.debug.stopDebugging(session); };
  const listeners = [
    vscode.debug.registerDebugAdapterTrackerFactory("meo", {
      createDebugAdapterTracker(candidate) {
        if (!matches(candidate)) return;
        return {
          onDidSendMessage(message) {
            if (message.event === "exited") code = message.body.exitCode;
            if (message.event === "output" && message.body.output)
              run.appendOutput(message.body.output.replace(/\r?\n/g, "\r\n"), undefined, test.item);
          },
          // Windows can report a pipe read error after LLDB already sent
          // exited and terminated. Preserve the completed target outcome.
          onError() { if (code === undefined) finish("error"); },
          onExit() { finish(code === undefined ? "error" : undefined); },
        };
      },
    }),
    vscode.debug.onDidStartDebugSession(candidate => {
      if (!matches(candidate)) return;
      session = candidate;
      if (token.isCancellationRequested) stop();
    }),
    vscode.debug.onDidTerminateDebugSession(candidate => {
      if (matches(candidate)) finish();
    }),
    token.onCancellationRequested(stop),
  ];
  try {
    if (token.isCancellationRequested) return "cancelled";
    const folder = vscode.workspace.getWorkspaceFolder(test.item.uri);
    if (!await vscode.debug.startDebugging(folder, config, { testRun: run })) return "error";
    const failure = await terminated;
    if (token.isCancellationRequested) return "cancelled";
    if (failure) return failure;
    if (code === undefined) return "interrupted";
    return code === 0 ? "passed" : code === 97 ? "failed" : "crashed";
  } finally {
    listeners.forEach(listener => listener.dispose());
  }
}

function registerTests(context, vscode, channel) {
  if (!vscode.tests?.createTestController) return;
  const controller = vscode.tests.createTestController("meo", "Meo");
  const workspace = vscode.workspace;
  const records = new WeakMap();
  const lifetime = new vscode.CancellationTokenSource();
  const active = new Set();
  let timer, revision = 0, disposed = false, queue = Promise.resolve();
  const enqueue = action => {
    const result = queue.then(() => disposed ? undefined : action());
    queue = result.catch(error => { if (!disposed) channel.appendLine(String(error)); });
    return result;
  };

  async function discover(root) {
    const uri = vscode.Uri.file(root);
    const project = controller.createTestItem(uri.toString(), path.basename(root), uri);
    const overlays = workspace.textDocuments.filter(doc => doc.isDirty && doc.uri.scheme === "file" &&
      doc.fileName.endsWith(".meo") && findProjectRoot(doc.fileName) === root)
      .map(doc => ({ path: doc.fileName, text: doc.getText() }));
    const files = new Map(overlays.map(file => [file.path, Buffer.from(file.text)]));
    const modules = new Map();
    let detail = "";
    try {
      const status = await invoke(vscode, root, ["--list", "--overlays"], lifetime.token, row => {
        if (!row.module) return;
        let group = modules.get(row.module);
        if (!group) {
          group = controller.createTestItem(row.module, row.module);
          project.children.add(group);
          modules.set(row.module, group);
        }
        if (row.event === "module" && row.status === "error")
          group.error = detail || "Cannot analyze " + row.module;
        if (row.event !== "test") return;
        const item = controller.createTestItem(row.name, row.name, vscode.Uri.file(row.path));
        item.range = sourceRange(vscode, row, files);
        records.set(item, { root, module: row.module, selector: row.module + "::" + row.name, item });
        group.children.add(item);
      }, text => { detail = (detail + text).slice(-65536); }, overlays);
      if (status === "failed") project.error = detail || "Meo test discovery failed.";
    } catch (error) {
      project.error = String(error);
    }
    return project;
  }

  function refresh() {
    clearTimeout(timer);
    const generation = ++revision;
    return enqueue(async () => {
      if (!workspace.isTrusted) return;
      // Limit background analysis to projects that actually contain test
      // modules. A workspace can also contain many vendored manifests.
      const sources = await workspace.findFiles("**/src/*_test/*.meo", "**/{build,dist,node_modules,.git}/**");
      const roots = new Set();
      for (const uri of sources) {
        if (uri.scheme !== "file") continue;
        const root = path.dirname(path.dirname(path.dirname(uri.fsPath)));
        if (fs.existsSync(path.join(root, "meo.toml")) || fs.existsSync(path.join(root, "meow.toml"))) roots.add(root);
      }
      const items = [];
      for (const root of roots) {
        if (disposed || revision !== generation) return;
        const project = await discover(root);
        if (project.children.size || project.error) items.push(project);
      }
      if (!disposed && revision === generation) controller.items.replace(items);
    });
  }
  function schedule() {
    ++revision;
    clearTimeout(timer);
    timer = setTimeout(() => refresh().catch(() => {}), 250);
  }

  async function execute(request, token, debug) {
    const run = controller.createTestRun(request);
    const cancel = new vscode.CancellationTokenSource();
    active.add(cancel);
    const listeners = [token, run.token].filter(Boolean).map(t =>
      t.onCancellationRequested(() => cancel.cancel()));
    if (token.isCancellationRequested || run.token?.isCancellationRequested) cancel.cancel();
    const outcomes = new Map();
    const pending = new Set(), excluded = new Set(request.exclude || []);
    const groups = [];
    const visit = item => {
      if (excluded.has(item)) return;
      const test = records.get(item);
      if (test) {
        if (!pending.has(test)) {
          pending.add(test);
          run.enqueued(item);
          groups.push([test]);
        }
        return;
      }
      const children = [];
      item.children.forEach(child => children.push(child));
      if (!debug && children.length && children.every(child =>
        records.has(child) && !excluded.has(child) && !pending.has(records.get(child)))) {
        const batch = children.map(child => records.get(child));
        for (const entry of batch) {
          pending.add(entry);
          run.enqueued(entry.item);
        }
        groups.push(batch);
      } else {
        if (!children.length && item.error) run.errored(item, new vscode.TestMessage(String(item.error)));
        children.forEach(visit);
      }
    };
    function outcome(test, status, message) {
      if (!pending.delete(test)) return;
      const item = test.item;
      outcomes.set(item, status);
      if (status === "passed") run.passed(item);
      else if (status === "failed") run.failed(item, new vscode.TestMessage("Test returned false."));
      else if (status === "skipped" || status === "cancelled") {
        run.appendOutput(test.selector + " " + status + "\r\n", undefined, item);
        run.skipped(item);
      } else {
        run.errored(item, new vscode.TestMessage(message || (status === "crashed" ?
          "Test process crashed or exited abnormally." : "Test " + status + ".")));
      }
    }
    try {
      (request.include || controller.items).forEach(visit);
      const saved = new Set();
      for (const group of groups) {
        const first = group[0], root = first.root;
        if (cancel.token.isCancellationRequested) break;
        try {
          if (!workspace.isTrusted) throw new Error("Trust this workspace to run Meo tests.");
          if (!saved.has(root) && !await saveProject(vscode, root)) {
            cancel.cancel();
            break;
          }
          saved.add(root);
          if (cancel.token.isCancellationRequested) break;
          if (debug) {
            run.started(first.item);
            outcome(first, await debugCase(vscode, first, run, cancel.token));
            continue;
          }
          const selection = group.length === 1 ? ["--test", first.selector] : ["--module", first.module];
          const lookup = new Map(group.map(entry => [entry.item.id, entry]));
          let detail = "", compileError = false, moduleSeen = false;
          const status = await invoke(vscode, root, [...selection, "--cancel-stdin"], cancel.token, row => {
            if (row.event === "module") {
              moduleSeen = true;
              compileError = row.status === "error";
            }
            const test = lookup.get(row.name);
            if (!test || row.module !== first.module) return;
            if (row.event === "started") run.started(test.item);
            if (row.event === "result" && row.status !== "skipped") outcome(test, row.status);
          }, text => {
            detail = (detail + text).slice(-65536);
            run.appendOutput(text.replace(/\r?\n/g, "\r\n"));
          });
          for (const test of group) {
            if (status === "cancelled") outcome(test, "cancelled");
            else if (!moduleSeen || compileError || status === "ok")
              outcome(test, "error", detail || "Compiler did not report the selected test.");
            else outcome(test, "skipped");
          }
        } catch (error) {
          channel.appendLine("Meo Test Explorer: " + String(error));
          for (const test of group) outcome(test, "error", String(error));
        }
      }
    } finally {
      for (const test of pending) outcome(test, "cancelled");
      listeners.forEach(listener => listener.dispose());
      active.delete(cancel);
      cancel.dispose();
      run.end();
    }
    return outcomes;
  }

  controller.refreshHandler = refresh;
  controller.resolveHandler = item => item ? undefined : refresh();
  const run = (request, token) => enqueue(() => execute(request, token, false));
  const debug = (request, token) => enqueue(() => execute(request, token, true));
  const runProfile = controller.createRunProfile("Run", vscode.TestRunProfileKind.Run, run, true);
  const debugProfile = controller.createRunProfile("Debug", vscode.TestRunProfileKind.Debug, debug, true);
  const watcher = workspace.createFileSystemWatcher("**/{*.meo,meo.toml,meo.lock,meo.sources.lock,meow.toml}");
  context.subscriptions.push(watcher, watcher.onDidCreate(schedule), watcher.onDidChange(schedule),
    watcher.onDidDelete(schedule), workspace.onDidGrantWorkspaceTrust(schedule),
    workspace.onDidChangeTextDocument(event => {
      if (event.document.fileName.endsWith(".meo")) schedule();
    }),
    workspace.onDidCloseTextDocument(doc => { if (doc.isDirty || doc.fileName.endsWith(".meo")) schedule(); }),
    workspace.onDidChangeWorkspaceFolders(schedule),
    workspace.onDidChangeConfiguration(event => { if ((event.affectsConfiguration("meo.compilerPath") || event.affectsConfiguration("meow.executablePath"))) schedule(); }),
    { dispose() {
      disposed = true;
      clearTimeout(timer);
      lifetime.cancel();
      for (const source of active) source.cancel();
      lifetime.dispose();
      void queue.finally(() => controller.dispose());
    } });
  schedule();
  return { controller, runProfile, debugProfile };
}

module.exports = { registerTests };
