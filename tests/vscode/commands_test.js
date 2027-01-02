"use strict";

const assert = require("assert");
const childProcess = require("child_process");
const fs = require("fs");
const os = require("os");
const path = require("path");

const extension = require("../../editors/vscode/extension.js");


class Uri {
  constructor(fsPath) {
    this.scheme = "file";
    this.fsPath = path.resolve(fsPath);
  }
  static file(fsPath) {
    return new Uri(fsPath);
  }
}


class DebugAdapterExecutable {
  constructor(command, args, options) {
    this.command = command;
    this.args = args;
    this.options = options;
  }
}


function fakeVscode(compiler, workspace) {
  const state = {
    commands: new Map(),
    errors: [],
    errorActions: [],
    infos: [],
    output: "",
    shown: false,
    provider: null,
    adapterFactory: null,
    started: [],
    inputs: [],
  };
  const disposable = { dispose() {} };
  const vscode = {
    Uri,
    DebugAdapterExecutable,
    ProgressLocation: { Notification: 1 },
    workspace: {
      workspaceFolders: [{ uri: Uri.file(workspace), name: "test" }],
      getConfiguration(section) {
        assert.strictEqual(section, "meo");
        return {
          get(key, fallback) {
            if (key === "programArgs") return state.args || [];
            return key === "compilerPath" ? compiler : fallback;
          },
        };
      },
      getWorkspaceFolder(uri) {
        return uri.fsPath.startsWith(workspace)
          ? { uri: Uri.file(workspace), name: "test" } : undefined;
      },
    },
    window: {
      activeTextEditor: undefined,
      withProgress(_, task) { return task(null, state.token); },
      showWarningMessage() { return Promise.resolve(state.choice); },
      createTerminal(options) {
        state.terminal = options;
        return { show() {
          const result = childProcess.spawnSync(options.shellPath, options.shellArgs,
            { cwd: options.cwd, input: "from stdin\n", encoding: "utf8" });
          assert.strictEqual(result.status, 0, result.stderr);
          state.output += result.stdout.replace(/\r\n/gu, "\n");
        } };
      },
      createOutputChannel(name) {
        assert.strictEqual(name, "Meo");
        return {
          append(text) { state.output += text; },
          appendLine(text) { state.output += text + "\n"; },
          show() { state.shown = true; },
          dispose() {},
        };
      },
      showInputBox() {
        return Promise.resolve(state.inputs.shift());
      },
      showOpenDialog() {
        return Promise.resolve([Uri.file(workspace)]);
      },
      showInformationMessage(message, ...items) {
        state.infos.push({ message, items });
        return Promise.resolve(undefined);
      },
      showErrorMessage(message, ...items) {
        state.errors.push(message);
        state.errorActions.push(items);
        return Promise.resolve(undefined);
      },
      setStatusBarMessage() {},
    },
    commands: {
      registerCommand(id, handler) {
        state.commands.set(id, handler);
        return disposable;
      },
      executeCommand() { return Promise.resolve(); },
    },
    debug: {
      registerDebugConfigurationProvider(type, provider) {
        assert.strictEqual(type, "meo");
        state.provider = provider;
        return disposable;
      },
      registerDebugAdapterDescriptorFactory(type, factory) {
        assert.strictEqual(type, "meo");
        state.adapterFactory = factory;
        return disposable;
      },
      startDebugging(folder, config) {
        state.started.push({ folder, config });
        return Promise.resolve(true);
      },
    },
  };
  return { vscode, state };
}


async function main() {
  const index = process.argv.indexOf("--compiler");
  if (index < 0 || !process.argv[index + 1]) {
    throw new Error("usage: commands_test.js --compiler <meo executable>");
  }
  const { wordPattern } = require("../../editors/vscode/language-configuration.json");
  const identifier = new RegExp("^" + wordPattern.pattern + "$", wordPattern.flags);
  assert.ok(identifier.test("★đếm٢") && identifier.test("𐐀"));
  assert.ok(!identifier.test("٢abc") && !identifier.test("𝟡x"));
  const compiler = path.resolve(process.argv[index + 1]);
  const work = fs.mkdtempSync(path.join(os.tmpdir(), "meo-phase2-"));
  const { resolveCompilerPath } = require("../../editors/vscode/src/project");
  const originalPath = process.env.PATH;
  const install = path.join(work, "Meow install");
  fs.mkdirSync(install);
  fs.mkdirSync(path.join(work, "meow")); // A directory must not shadow a command.
  try {
    process.env.PATH = [work, install].join(path.delimiter);
    for (const name of ["meo", "meow"]) {
      const file = path.join(install, name + (process.platform === "win32" ? ".exe" : ""));
      fs.writeFileSync(file, "", { mode: 0o755 });
      // Windows PATHEXT may spell the same executable with an uppercase suffix.
      assert.strictEqual(fs.realpathSync.native(resolveCompilerPath(name, work)), fs.realpathSync.native(file));
    }
  } finally {
    process.env.PATH = originalPath;
  }
  const fake = fakeVscode(compiler, work);
  const context = { subscriptions: [] };
  extension.activate(context, fake.vscode);
  const state = fake.state;

  for (const id of ["meo.createProject", "meo.build", "meo.run", "meo.debug"]) {
    assert.ok(state.commands.has(id), "missing command " + id);
  }

  state.inputs.push("editor_probe");
  await state.commands.get("meo.createProject")();
  const project = path.join(work, "editor_probe");
  const source = path.join(project, "src", "editor_probe", "main.meo");
  assert.ok(fs.existsSync(path.join(project, "meo.toml")), "create did not publish manifest");
  assert.ok(fs.existsSync(source), "create did not publish source");
  assert.ok(state.output.includes("Meo create completed successfully."), state.output);
  assert.deepStrictEqual(state.errors, []);

  fake.vscode.window.activeTextEditor = {
    document: { uri: Uri.file(source) },
  };
  await state.commands.get("meo.build")();
  assert.deepStrictEqual(state.errors, []);
  assert.ok(state.output.includes("Meo build completed successfully."), state.output);
  const artifact = path.join(project, "build", "editor_probe" +
    (process.platform === "win32" ? ".exe" : ""));
  assert.ok(fs.existsSync(artifact), "build did not publish " + artifact);

  await state.commands.get("meo.run")();
  assert.deepStrictEqual(state.errors, []);
  assert.ok(state.output.includes("Hello, world!"), state.output);
  assert.strictEqual(state.terminal.cwd, project);
  assert.deepStrictEqual(state.terminal.shellArgs, ["run"]);
  assert.ok(await state.commands.get("meo.check")());
  const testDir = path.join(project, "src", "editor_probe_test");
  fs.mkdirSync(testDir);
  fs.writeFileSync(path.join(testDir, "main.meo"),
    "module editor_probe_test;\npublic bool test_ok() { return true; }\n");
  assert.ok(await state.commands.get("meo.test")(), state.output);
  assert.ok(state.output.includes("PASS editor_probe_test::test_ok"));
  const original = fs.readFileSync(source);
  fs.writeFileSync(source, [
    "module editor_probe;", "import std.console as io;", "import std.process as p;",
    "void main() {", "    try {",
    "        io.print(p.argumentOr(0, \"missing\"));",
    "        io.print(p.argumentOr(1, \"missing\"));",
    "        io.print(p.argumentOr(2, \"missing\"));",
    "        io.LineResult line = io.readLine(); if (line.available) { io.print(line.value); } else { io.print(\"EOF\"); }",
    "    } catch (p.ProcessError errorValue) { p.setExitCode(1); }", "}",
  ].join("\n"));
  state.args = ["two words", "B\u00ecnh", ""];
  await state.commands.get("meo.run")();
  assert.deepStrictEqual(state.terminal.shellArgs, ["run", "--", ...state.args]);
  assert.ok(state.output.includes("two words\nB\u00ecnh\n\nfrom stdin"), state.output);
  fs.writeFileSync(source, original);
  const dirty = { uri: Uri.file(source), isDirty: true, save: async () => false };
  const other = path.join(work, "other");
  fs.mkdirSync(other);
  fs.writeFileSync(path.join(other, "meo.toml"), "");
  fake.vscode.workspace.textDocuments = [dirty, {
    uri: Uri.file(path.join(other, "file.meo")), isDirty: true,
    save() { throw new Error("unrelated save"); },
  }];
  const before = state.output;
  for (const command of ["check", "build", "run", "test", "debug"])
    assert.strictEqual(await state.commands.get("meo." + command)(), false);
  assert.strictEqual(state.output, before);
  state.choice = "Save";
  assert.strictEqual(await state.commands.get("meo.build")(), false);
  assert.ok(state.errors.pop().includes("saving failed"));
  dirty.save = async () => { dirty.isDirty = false; return true; };
  assert.ok(await state.commands.get("meo.check")());
  state.token = { isCancellationRequested: true };
  assert.strictEqual(await state.commands.get("meo.test")(), false);
  assert.ok(state.output.includes("Meo test cancelled."));
  state.token = undefined;

  await state.commands.get("meo.debug")();
  assert.strictEqual(state.started.length, 1, "debug command did not start a session");
  const started = state.started[0];
  assert.strictEqual(started.config.type, "meo");
  assert.strictEqual(started.config.request, "launch");
  assert.strictEqual(path.resolve(started.config.projectRoot), path.resolve(project));
  assert.strictEqual(path.resolve(started.config.sourceFile), path.resolve(source));
  assert.ok(state.provider, "debug configuration provider not registered");
  assert.ok(state.adapterFactory, "debug adapter descriptor factory not registered");
  const resolved = await state.provider.resolveDebugConfiguration(started.folder, started.config);
  assert.strictEqual(path.resolve(resolved.projectRoot), path.resolve(project));
  const descriptor = state.adapterFactory.createDebugAdapterDescriptor({
    configuration: resolved,
  });
  assert.strictEqual(path.resolve(descriptor.command), path.resolve(compiler));
  assert.deepStrictEqual(descriptor.args, ["debug", "--dap", "--", ...state.args]);
  const override = state.adapterFactory.createDebugAdapterDescriptor({
    configuration: { ...resolved, args: [] },
  });
  assert.deepStrictEqual(override.args, ["debug", "--dap"]);
  assert.strictEqual(path.resolve(descriptor.options.cwd), path.resolve(project));

  const fromProgram = await state.provider.resolveDebugConfiguration(
    fake.vscode.workspace.workspaceFolders[0], {
      type: "meo", request: "launch", name: "from program",
      program: source, cwd: work,
    });
  assert.strictEqual(path.resolve(fromProgram.projectRoot), path.resolve(project));

  const missing = fakeVscode(path.join(work, "missing-meo"), work);
  const missingContext = { subscriptions: [] };
  extension.activate(missingContext, missing.vscode);
  missing.vscode.window.activeTextEditor = {
    document: { uri: Uri.file(source) },
  };
  await missing.state.commands.get("meo.debug")();
  assert.ok(missing.state.errors.some(message => message.includes("cannot find compiler")),
    "missing compiler did not produce an actionable error");
  assert.strictEqual(missing.state.started.length, 0);
  assert.ok(missing.state.errorActions[0].includes("Open Settings"));
  assert.ok(missing.state.errorActions[0].includes("Show Output"));
  missing.state.errors.length = 0;
  assert.strictEqual(missing.state.provider.resolveDebugConfiguration(
    missing.vscode.workspace.workspaceFolders[0], {
      type: "meo", request: "launch", name: "missing compiler", program: source,
    }), undefined);
  assert.ok(missing.state.errors.some(message => message.includes("cannot find compiler")));
  assert.ok(missing.state.errorActions.at(-1).includes("Open Settings"));

  missing.vscode.window.activeTextEditor = {
    document: { uri: Uri.file(source) },
  };
  missing.state.errors.length = 0;
  missing.state.errorActions.length = 0;
  missing.state.shown = false;
  await missing.state.commands.get("meo.build")();
  assert.ok(missing.state.errors.at(-1).includes("cannot find compiler"));
  assert.ok(missing.state.errorActions.at(-1).includes("Open Settings"));
  assert.strictEqual(missing.state.shown, true);

  const savedLldb = process.env.MEO_LLDB_DAP;
  process.env.MEO_LLDB_DAP = path.join(work, "missing-lldb-dap");
  try {
    const lldbFake = fakeVscode(compiler, work);
    const lldbContext = { subscriptions: [] };
    extension.activate(lldbContext, lldbFake.vscode);
    lldbFake.vscode.window.activeTextEditor = {
      document: { uri: Uri.file(source) },
    };
    await lldbFake.state.commands.get("meo.debug")();
    assert.strictEqual(lldbFake.state.started.length, 0);
    assert.ok(lldbFake.state.errors.at(-1).includes("LLDB DAP not found"));
    assert.ok(lldbFake.state.errorActions.at(-1).includes("Show Output"));
    assert.strictEqual(lldbFake.state.provider.resolveDebugConfiguration(
      lldbFake.vscode.workspace.workspaceFolders[0], {
        type: "meo", request: "launch", name: "missing lldb", program: source,
      }), undefined);
  } finally {
    if (savedLldb === undefined) delete process.env.MEO_LLDB_DAP;
    else process.env.MEO_LLDB_DAP = savedLldb;
  }

  const adapterPath = childProcess.execFileSync(compiler, ["debug", "--adapter-path"],
    { cwd: project, encoding: "utf8" }).trim();
  assert.strictEqual(descriptor.options.env.MEO_LLDB_DAP, adapterPath);
  try {
    process.env.MEO_LLDB_DAP = compiler;
    assert.strictEqual(state.adapterFactory.createDebugAdapterDescriptor({
      configuration: resolved,
    }), undefined);
    assert.ok(state.errors.pop().includes("incompatible LLDB DAP"));
  } finally {
    if (savedLldb === undefined) delete process.env.MEO_LLDB_DAP;
    else process.env.MEO_LLDB_DAP = savedLldb;
  }

  const missingLldb = childProcess.spawnSync(compiler, ["debug", "--dap"], {
    cwd: project,
    env: { ...process.env, MEO_LLDB_DAP: path.join(work, "missing-lldb-dap") },
    input: "",
    encoding: "utf8",
    timeout: 60000,
  });
  assert.notStrictEqual(missingLldb.status, 0);
  assert.ok((missingLldb.stderr || "").includes("LLDB DAP not found"),
    "missing LLDB diagnostic was unclear: " + (missingLldb.stderr || ""));

  const commands = require("../../editors/vscode/src/commands.js");
  state.errors.length = 0;
  state.errorActions.length = 0;
  state.shown = false;
  const channel = fake.vscode.window.createOutputChannel("Meo");
  let disposed = false;
  const stop = await commands.runCompiler(fake.vscode, channel, process.execPath,
    ["-e", "setTimeout(() => {}, 5000)"], project, {
      onCancellationRequested(cancel) {
        const timer = setTimeout(cancel, 80);
        return { dispose() { clearTimeout(timer); disposed = true; } };
      },
    });
  assert.ok(stop.cancelled && disposed, JSON.stringify(stop));
  commands.reportResult(fake.vscode, channel, "build", compiler,
    { code: 2, stderr: "unsupported target 'not-a-target'\n" });
  assert.ok(state.errors.at(-1).includes("unsupported target"));
  assert.ok(state.errorActions.at(-1).includes("Show Output"));
  assert.strictEqual(state.shown, true);

  fake.vscode.window.activeTextEditor = {
    document: { uri: Uri.file(path.join(work, "outside.meo")) },
  };
  state.errors.length = 0;
  state.errorActions.length = 0;
  state.shown = false;
  await state.commands.get("meo.build")();
  assert.strictEqual(state.errors.length, 1);
  assert.ok(state.errors[0].includes("meo.toml"), state.errors[0]);
  assert.ok(state.errorActions[0].includes("Create CLI Project"));
  assert.ok(state.errorActions[0].includes("Show Output"));
  assert.strictEqual(state.shown, true);

  console.log("PASS Meo VS Code CLI commands");
}


main().catch(error => {
  console.error(error && error.stack ? error.stack : error);
  process.exitCode = 1;
});
