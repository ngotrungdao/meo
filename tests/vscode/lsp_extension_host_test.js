"use strict";

const assert = require("assert");
const fs = require("fs");
const path = require("path");
const vscode = require("vscode");


function writeReport(reportPath, value) {
  if (reportPath) fs.writeFileSync(reportPath,
    JSON.stringify(value, null, 2) + "\n", "utf8");
}


function waitForDiagnostics(uri, predicate, timeout, label) {
  return new Promise((resolve, reject) => {
    let disposed;
    const finish = value => {
      clearTimeout(timer);
      if (disposed) disposed.dispose();
      resolve(value);
    };
    const check = () => {
      const diagnostics = vscode.languages.getDiagnostics(uri);
      if (predicate(diagnostics)) finish(diagnostics);
    };
    disposed = vscode.languages.onDidChangeDiagnostics(event => {
      if (event.uris.some(item => item.toString() === uri.toString())) check();
    });
    const timer = setTimeout(() => {
      if (disposed) disposed.dispose();
      reject(new Error("timed out waiting for " + label));
    }, timeout);
    check();
  });
}


function positionAt(text, needle, offset) {
  const index = typeof needle === "number" ? needle : text.indexOf(needle) + (offset || 0);
  const prefix = text.slice(0, index);
  const line = (prefix.match(/\n/gu) || []).length;
  const before = prefix.slice(prefix.lastIndexOf("\n") + 1);
  return new vscode.Position(line, before.length);
}

function hoverTextFrom(hovers) {
  return (hovers || []).map(hover => {
    const contents = hover.contents;
    if (Array.isArray(contents)) return contents.map(item =>
      typeof item === "string" ? item : item.value).join("\n");
    return typeof contents === "string" ? contents :
      (contents && contents.value ? contents.value : "");
  }).join("\n");
}

function delay(milliseconds) {
  return new Promise(resolve => setTimeout(resolve, milliseconds));
}


async function run() {
  const reportPath = process.env.MEO_EXTENSION_HOST_REPORT;
  const compiler = process.env.MEO_TEST_COMPILER;
  const project = process.env.MEO_TEST_PROJECT;
  const mainPath = process.env.MEO_TEST_MAIN;
  const helperPath = process.env.MEO_TEST_HELPER;
  const secondMainPath = process.env.MEO_TEST_MAIN2;
  const secondHelperPath = process.env.MEO_TEST_HELPER2;
  const report = { ok: false };
  const stage = (name, extra) => {
    Object.assign(report, { stage: name }, extra || {});
    writeReport(reportPath, report);
  };
  try {
    assert.ok(compiler && project && mainPath && helperPath &&
      secondMainPath && secondHelperPath,
      "LSP extension host environment is incomplete");
    const extension = vscode.extensions.getExtension("meo-lang.meo");
    assert.ok(extension, "installed Meo extension was not discovered");
    await extension.activate();
    await vscode.workspace.getConfiguration("meo").update(
      "compilerPath", compiler, vscode.ConfigurationTarget.Global);
    const mainText = fs.readFileSync(mainPath, "utf8");
    const helperText = fs.readFileSync(helperPath, "utf8");
    const mainDocument = await vscode.workspace.openTextDocument(
      vscode.Uri.file(mainPath));
    const editor = await vscode.window.showTextDocument(mainDocument, { preview: false });
    report.source = mainPath;
    stage("opened-lsp-document");

    const callPosition = positionAt(mainText, "add(2)");
    // Drive the installed providers with real VS Code cancellation tokens.
    // Hold replies until cancellation so timing never depends on pipe latency.
    const installed = name => require(path.join(extension.extensionPath, "src", "lsp", name));
    const { JsonRpcConnection } = installed("rpc.js");
    const { makeHoverProvider, makeDefinitionProvider, makeCompletionProvider, makeSignatureProvider, makeRenameProvider } = installed("providers.js");
    const { makePresentationProvider } = installed("providers.js");
    for (const [make, provide] of [
                                   [makePresentationProvider, "provideDocumentSemanticTokens"],
                                   [makePresentationProvider, "provideInlayHints"],
                                   [makePresentationProvider, "provideDocumentFormattingEdits"],
                                   [makePresentationProvider, "provideCodeActions"],
                                   [makeHoverProvider, "provideHover"],
                                   [makeCompletionProvider, "provideCompletionItems"],
                                   [makeSignatureProvider, "provideSignatureHelp"],
                                   [makeRenameProvider, "prepareRename"],
                                   [makeDefinitionProvider, "provideDefinition"]]) {
      const rpc = Object.create(JsonRpcConnection.prototype);
      const sent = [];
      rpc.pending = new Map();
      rpc.nextId = 1;
      rpc._write = message => { sent.push(message); return true; };
      const source = new vscode.CancellationTokenSource();
      try {
        const provider = make(vscode, (doc, method, params, token) => {
          assert.strictEqual(token, source.token);
          return rpc.request(method, params, 1000, token);
        });
        const at = new vscode.Range(callPosition, callPosition);
        const args = provide === "provideDocumentSemanticTokens" ? [] :
          provide === "provideCodeActions" ? [at, { diagnostics: [{ range: at, code: 2771956789, source: "meo" }] }] :
          provide === "provideInlayHints" ? [at] : [callPosition];
        const result = provider[provide](mainDocument, ...args, source.token);
        source.cancel();
        await assert.rejects(result, { code: -32800 });
        assert.strictEqual(sent.length, 2);
        assert.strictEqual(sent[1].method, "$/cancelRequest");
        assert.strictEqual(sent[1].params.id, sent[0].id);
        rpc._dispatch({ id: sent[0].id, result: null });
        assert.strictEqual(rpc.pending.size, 0);
      } finally {
        source.dispose();
      }
    }
    const definition = await vscode.commands.executeCommand(
      "vscode.executeDefinitionProvider", mainDocument.uri, callPosition);
    assert.ok(Array.isArray(definition) && definition.length,
      "definition provider returned no location");
    const target = definition[0];
    assert.strictEqual(path.resolve(target.uri.fsPath).toLowerCase(),
      path.resolve(helperPath).toLowerCase(),
      "definition did not reach the helper file");
    const expectedLine = helperText.split(/\r?\n/u)
      .findIndex(line => line.includes("int64 add"));
    assert.strictEqual(target.range.start.line, expectedLine,
      "definition range is not at the helper function declaration");
    report.definition = {
      uri: target.uri.fsPath, line: target.range.start.line,
    };
    stage("definition-ok", { definition: report.definition });

    const callStart = mainDocument.positionAt(mainText.indexOf("add(2)"));
    const suggestions = await vscode.commands.executeCommand("vscode.executeCompletionItemProvider",
      mainDocument.uri, callStart.translate(0, 2));
    const add = suggestions.items.find(item => item.label === "add" &&
      item.kind === vscode.CompletionItemKind.Function);
    assert.ok(add && add.insertText === "add");
    assert.strictEqual(mainDocument.getText(add.range.replacing || add.range), "add");
    const signatures = await vscode.commands.executeCommand("vscode.executeSignatureHelpProvider",
      mainDocument.uri, callStart.translate(0, 4));
    assert.strictEqual(signatures.activeParameter, 0);
    assert.ok(signatures.signatures[0].label.includes("add(int64 aValue)"));
    stage("cursor-providers");
    const hoverPosition = positionAt(mainText, "total == 999");
    const hovers = await vscode.commands.executeCommand(
      "vscode.executeHoverProvider", mainDocument.uri, hoverPosition);
    assert.ok(Array.isArray(hovers) && hovers.length,
      "hover provider returned no result");
    const hoverText = hoverTextFrom(hovers);
    assert.ok(hoverText.includes("int64") && hoverText.includes("total") &&
      hoverText.includes("local"), "hover did not show typed local information: " + hoverText);
    report.hover = hoverText.slice(0, 500);
    stage("hover-ok", { hover: report.hover });

    // VS Code may cancel presentation queries while its renderer refreshes.
    // Only that explicit cancellation is transient; backend errors fail immediately.
    async function presentationQuery(command, ...args) {
      for (let attempt = 0; ; attempt++) {
        try { return await vscode.commands.executeCommand(command, ...args); }
        catch (error) {
          if (error?.name !== "Canceled" || attempt === 4) throw error;
          report.presentationCancellations ??= {};
          report.presentationCancellations[command] = (report.presentationCancellations[command] || 0) + 1;
          await delay(100);
        }
      }
    }
    stage("semantic-tokens-query");
    const tokens = await presentationQuery("vscode.provideDocumentSemanticTokens", mainDocument.uri);
    assert.ok(tokens?.data?.length >= 5, "missing semantic tokens");
    const entire = () => new vscode.Range(mainDocument.positionAt(0), mainDocument.positionAt(mainDocument.getText().length));
    stage("inlay-hints-query");
    const hints = await presentationQuery("vscode.executeInlayHintProvider", mainDocument.uri, entire());
    assert.ok(hints.some(h => h.label === ": int64"), JSON.stringify(hints));
    async function restoreEdit(document, original, label) {
      assert.notStrictEqual(document.getText(), original, label + " did not change the document");
      if (process.platform === "darwin" && process.env.MEO_TEST_LOCKED_MAC === "1" &&
          !vscode.window.state.focused) {
        // A locked desktop does not dispatch native Undo. Exercise the real
        // provider and verify restoration separately, without claiming Undo.
        (report.skippedUndo ??= []).push(label);
        const restore = new vscode.WorkspaceEdit();
        restore.replace(document.uri, new vscode.Range(document.positionAt(0),
          document.positionAt(document.getText().length)), original);
        assert.ok(await vscode.workspace.applyEdit(restore));
      } else {
        await vscode.commands.executeCommand("undo");
      }
      await until(() => document.getText() === original, label + " did not restore the original text");
    }
    const messy = mainText.replace("    int64 total", "int64 total");
    assert.ok(await editor.edit(builder => builder.replace(entire(), messy)));
    assert.strictEqual(mainDocument.getText(), messy);
    const format = await vscode.commands.executeCommand("vscode.executeFormatDocumentProvider",
      mainDocument.uri, { tabSize: 4, insertSpaces: true });
    assert.ok(format.length);
    await editor.edit(builder => format.forEach(edit => builder.replace(edit.range, edit.newText)));
    assert.strictEqual(mainDocument.getText(), mainText);
    await restoreEdit(mainDocument, messy, "format");
    const missing = mainText.replace("return;", "print(total);");
    await editor.edit(builder => builder.replace(entire(), missing));
    const errors = await waitForDiagnostics(mainDocument.uri,
      list => list.some(d => d.code === 2771956789), 15000, "missing import");
    const fixes = await vscode.commands.executeCommand("vscode.executeCodeActionProvider",
      mainDocument.uri, errors.find(d => d.code === 2771956789).range);
    const fix = fixes.find(f => f.title.includes("std.console"));
    assert.ok(fix?.edit, JSON.stringify(fixes));
    const preview = fix.edit.get(mainDocument.uri);
    assert.strictEqual(preview.length, 1);
    await editor.edit(builder => builder.replace(preview[0].range, preview[0].newText));
    await waitForDiagnostics(mainDocument.uri, list => !list.length, 15000, "rechecked import");
    await restoreEdit(mainDocument, missing, "import fix");
    stage("semantic-hints-import-format-restored");

    const unicode = mainText.replace("void main", "// \ud83d\ude00\nvoid main")
      .replaceAll("total", "tValue\u1ed5ng");
    await editor.edit(builder => builder.replace(
      new vscode.Range(0, 0, mainDocument.lineCount, 0), unicode));
    assert.ok(mainDocument.isDirty);
    const outline = await vscode.commands.executeCommand(
      "vscode.executeDocumentSymbolProvider", mainDocument.uri);
    const local = outline.find(item => item.name === "tValue\u1ed5ng");
    assert.ok(local, JSON.stringify(outline));
    assert.strictEqual(local.kind, vscode.SymbolKind.Variable);
    const range = local.selectionRange || local.location.range;
    assert.strictEqual(mainDocument.getText(range), local.name);
    assert.strictEqual(range.start.line, 4);
    stage("unicode-outline");

    const brokenText = "module lsp_editor;\nvoid main() {\n" +
      "    int64 badValue = missing_value;\n}\n";
    const brokenWait = waitForDiagnostics(mainDocument.uri,
      diagnostics => diagnostics.length > 0, 60000, "broken-file diagnostic");
    await editor.edit(builder => builder.replace(
      new vscode.Range(0, 0, mainDocument.lineCount, 0), brokenText));
    const brokenDiagnostics = await brokenWait;
    assert.ok(brokenDiagnostics.some(item => item.message.includes("missing_value")),
      "inline diagnostic did not describe the edit: " +
      brokenDiagnostics.map(item => item.message).join(" | "));
    assert.strictEqual(brokenDiagnostics[0].range.start.line, 2,
      "inline diagnostic range did not follow the edit");
    report.brokenDiagnostic = {
      message: brokenDiagnostics[0].message,
      line: brokenDiagnostics[0].range.start.line,
    };
    stage("diagnostic-shown", { brokenDiagnostic: report.brokenDiagnostic });

    const clearWait = waitForDiagnostics(mainDocument.uri,
      diagnostics => diagnostics.length === 0, 60000, "cleared diagnostics");
    await editor.edit(builder => builder.replace(
      new vscode.Range(0, 0, mainDocument.lineCount, 0), mainText));
    await clearWait;
    assert.strictEqual(vscode.languages.getDiagnostics(mainDocument.uri).length, 0,
      "diagnostics were not cleared after restoring the document");
    const hoverAgain = await vscode.commands.executeCommand(
      "vscode.executeHoverProvider", mainDocument.uri, hoverPosition);
    const hoverAgainText = hoverTextFrom(hoverAgain);
    assert.ok(hoverAgainText.includes("total"),
      "hover stopped working after the document was restored: " +
      JSON.stringify(hoverAgain));
    report.cleared = true;
    const secondMainText = fs.readFileSync(secondMainPath, "utf8");
    const secondHelperText = fs.readFileSync(secondHelperPath, "utf8");
    const secondDocument = await vscode.workspace.openTextDocument(
      vscode.Uri.file(secondMainPath));
    await vscode.window.showTextDocument(secondDocument, { preview: false });
    const secondHoverPosition = positionAt(secondMainText, "secondValue == 999");
    let secondHoverText = "";
    const secondHoverDeadline = Date.now() + 60000;
    while (Date.now() < secondHoverDeadline) {
      secondHoverText = hoverTextFrom(await vscode.commands.executeCommand(
        "vscode.executeHoverProvider", secondDocument.uri, secondHoverPosition));
      if (secondHoverText.includes("secondValue")) break;
      await delay(300);
    }
    assert.ok(secondHoverText.includes("secondValue") &&
      secondHoverText.includes("int64"),
      "second project root did not get typed hover: " + secondHoverText);
    const secondDefinition = await vscode.commands.executeCommand(
      "vscode.executeDefinitionProvider", secondDocument.uri,
      positionAt(secondMainText, "add(5)"));
    assert.ok(Array.isArray(secondDefinition) && secondDefinition.length &&
      path.resolve(secondDefinition[0].uri.fsPath).toLowerCase() ===
      path.resolve(secondHelperPath).toLowerCase(),
      "multi-root definition did not reach the second project helper");
    assert.strictEqual(secondDefinition[0].range.start.line,
      secondHelperText.split(/\r?\n/u).findIndex(line => line.includes("int64 add")),
      "multi-root definition returned the wrong declaration");
    const found = await vscode.commands.executeCommand("vscode.executeWorkspaceSymbolProvider", "add");
    for (const file of [helperPath, secondHelperPath])
      assert.ok(found.some(item => item.name === "add" &&
        path.resolve(item.location.uri.fsPath).toLowerCase() === path.resolve(file).toLowerCase()));
    const refs = await vscode.commands.executeCommand("vscode.executeReferenceProvider",
      secondDocument.uri, positionAt(secondMainText, "add(5)"));
    assert.strictEqual(refs.length, 2);
    assert.ok(refs.every(item => path.dirname(item.uri.fsPath).toLowerCase() ===
      path.dirname(secondHelperPath).toLowerCase()));
    const marks = await vscode.commands.executeCommand("vscode.executeDocumentHighlights",
      secondDocument.uri, secondHoverPosition);
    assert.strictEqual(marks.length, 2);
    const rename = await vscode.commands.executeCommand("vscode.executeDocumentRenameProvider",
      secondDocument.uri, positionAt(secondMainText, "add(5)"), "sum");
    assert.strictEqual(rename.size, 2);
    for (const [uri, edits] of rename.entries()) {
      assert.strictEqual(path.dirname(uri.fsPath).toLowerCase(), path.dirname(secondHelperPath).toLowerCase());
      assert.strictEqual(edits.length, 1);
      assert.strictEqual(edits[0].newText, "sum");
    }
    assert.strictEqual(secondDocument.getText(), secondMainText);
    assert.strictEqual(fs.readFileSync(secondHelperPath, "utf8"), secondHelperText);
    await vscode.window.showTextDocument(secondDocument);
    const localRename = await vscode.commands.executeCommand("vscode.executeDocumentRenameProvider",
      secondDocument.uri, secondHoverPosition, "đếm");
    assert.strictEqual(localRename.size, 1);
    assert.ok(await vscode.workspace.applyEdit(localRename));
    assert.strictEqual(secondDocument.getText(), secondMainText.replaceAll("secondValue", "đếm"));
    const word = secondDocument.getWordRangeAtPosition(positionAt(secondDocument.getText(), "đếm", 1));
    assert.ok(word, "renamed Unicode identifier must be selectable");
    assert.strictEqual(secondDocument.getText(word), "đếm");
    await restoreEdit(secondDocument, secondMainText, "rename");
    const aliasRename = await vscode.commands.executeCommand("vscode.executeDocumentRenameProvider",
      secondDocument.uri, positionAt(secondMainText, "io.print"), "output");
    assert.strictEqual(aliasRename.size, 1);
    assert.ok(await vscode.workspace.applyEdit(aliasRename));
    assert.strictEqual(secondDocument.getText(), secondMainText.replace("as io;", "as output;")
      .replace("io.print", "output.print"));
    await restoreEdit(secondDocument, secondMainText, "alias rename");
    const jump = positionAt(secondMainText, "outer;");
    const labelDefinition = await vscode.commands.executeCommand("vscode.executeDefinitionProvider",
      secondDocument.uri, jump);
    assert.strictEqual(labelDefinition.length, 1);
    assert.ok(labelDefinition[0].range.start.isEqual(positionAt(secondMainText, "outer:")));
    const labelMarks = await vscode.commands.executeCommand("vscode.executeDocumentHighlights",
      secondDocument.uri, jump);
    assert.strictEqual(labelMarks.length, 2);
    const labelRename = await vscode.commands.executeCommand("vscode.executeDocumentRenameProvider",
      secondDocument.uri, jump, "vòng");
    assert.strictEqual(labelRename.size, 1);
    assert.ok(await vscode.workspace.applyEdit(labelRename));
    assert.strictEqual(secondDocument.getText(), secondMainText.replace("outer:", "vòng:")
      .replace("break outer;", "break vòng;"));
    await restoreEdit(secondDocument, secondMainText, "loop rename");
    if (report.skippedUndo && secondDocument.isDirty) {
      // Applying inverse edits restores the text but leaves the dirty flag.
      assert.strictEqual(fs.readFileSync(secondMainPath, "utf8"), secondDocument.getText());
      assert.ok(await secondDocument.save());
    }
    stage("rename-restored");
    report.multiRoot = true;
    stage("multi-root-ok");
    const testDoc = await vscode.workspace.openTextDocument(
      vscode.Uri.file(path.join(project, "src", "lsp_editor_test", "main.meo")));
    await waitForDiagnostics(testDoc.uri, ds => ds.some(d => d.message.includes("missing")),
      20000, "test diagnostic");
    const buildDir = path.join(project, "build");
    if (process.platform !== "win32" && fs.existsSync(buildDir)) {
      assert.deepStrictEqual(fs.readdirSync(buildDir), [".meo-build.lock"]);
      assert.strictEqual(fs.statSync(path.join(buildDir, ".meo-build.lock")).size, 0);
    } else {
      assert.ok(!fs.existsSync(buildDir), "opening tests built a runner");
    }
    const extra = path.join(project, "..", "numbers", "src", "numbers");
    const numbers = path.join(extra, "numbers.meo");
    const exported = "module numbers;\npublic int64 plus(int64 nValue) { return nValue + 1; }\n";
    const changed = mainText.replace("module lsp_editor;",
      "module lsp_editor;\nimport numbers { plus };").replace("add(2)", "plus(2)");
    const edit = new vscode.WorkspaceEdit();
    edit.replace(mainDocument.uri, new vscode.Range(new vscode.Position(0, 0),
      mainDocument.positionAt(mainDocument.getText().length)), changed);
    assert.ok(await vscode.workspace.applyEdit(edit));
    await mainDocument.save();
    const resolved = await vscode.commands.executeCommand("vscode.executeDefinitionProvider",
      mainDocument.uri, positionAt(changed, "plus(2)"));
    assert.strictEqual(resolved[0].uri.fsPath.toLowerCase(), numbers.toLowerCase());
    fs.writeFileSync(numbers, exported.replace("plus", "other"));
    await waitForDiagnostics(mainDocument.uri, ds => ds.length > 0, 20000, "external edit");
    assert.strictEqual(vscode.languages.getDiagnostics(secondDocument.uri).length, 0);
    fs.writeFileSync(numbers, exported);
    await waitForDiagnostics(mainDocument.uri, ds => !ds.length, 20000, "external repair");
    if (process.env.MEO_TEST_GIT_SOURCE) {
      const gitSource = process.env.MEO_TEST_GIT_SOURCE;
      const gitOriginal = fs.readFileSync(gitSource);
      const prior = mainDocument.getText();
      const gitText = prior.replace("module lsp_editor;", "module lsp_editor;\nimport extras { doubleValue };").replace("plus(2)", "doubleValue(2)");
      const replaceGitText = async text => {
        const change = new vscode.WorkspaceEdit();
        change.replace(mainDocument.uri, new vscode.Range(new vscode.Position(0, 0), mainDocument.positionAt(mainDocument.getText().length)), text);
        assert.ok(await vscode.workspace.applyEdit(change));await mainDocument.save();
      };
      await replaceGitText(gitText);
      await waitForDiagnostics(mainDocument.uri, ds => !ds.length, 20000, "Git package import");
      const gitDefinition = await vscode.commands.executeCommand("vscode.executeDefinitionProvider", mainDocument.uri, positionAt(gitText, "doubleValue(2)"));
      assert.strictEqual(gitDefinition[0].uri.fsPath.toLowerCase(), gitSource.toLowerCase());
      fs.appendFileSync(gitSource, "\n");
      await waitForDiagnostics(mainDocument.uri, ds => ds.some(d => /changed|verified/.test(d.message)), 20000, "locked package tamper");
      fs.writeFileSync(gitSource, gitOriginal);
      await waitForDiagnostics(mainDocument.uri, ds => !ds.length, 20000, "locked package repair");
      const { execFileSync } = require("child_process");
      execFileSync(compiler, ["package", "upgrade", "extras"], { cwd: project, windowsHide: true, timeout: 120000 });
      const status = JSON.parse(execFileSync(compiler, ["package", "verify", "--json"], { cwd: project, windowsHide: true, timeout: 120000, encoding: "utf8" }));
      const selected = status.sources.find(source => source.name === "extras");
      const nextSource = path.join(project, ".meo", "packages", selected.snapshot, "extras", "src", "extras", "main.meo");
      assert.notStrictEqual(nextSource.toLowerCase(), gitSource.toLowerCase());
      let refreshed = false;const deadline = Date.now() + 30000;
      while (Date.now() < deadline) {
        const locations = await vscode.commands.executeCommand("vscode.executeDefinitionProvider", mainDocument.uri, positionAt(gitText, "doubleValue(2)"));
        if (locations?.[0]?.uri.fsPath.toLowerCase() === nextSource.toLowerCase()) { refreshed = true;break; }
        await delay(150);
      }
      assert.ok(refreshed, "source-lock change retained the old package graph");
      await replaceGitText(prior);
      await waitForDiagnostics(mainDocument.uri, ds => !ds.length, 20000, "Git package restoration");
      report.gitPackage = true;
    }
    stage("refresh-ok");
    const compilerDirectory = path.dirname(compiler);
    const alternateCompiler = compilerDirectory + path.sep + ".." + path.sep +
      path.basename(compilerDirectory) + path.sep + path.basename(compiler);
    await vscode.workspace.getConfiguration("meo").update(
      "compilerPath", alternateCompiler, vscode.ConfigurationTarget.Global);
    let restarted = false;
    let restartedSecond = false;
    const restartDeadline = Date.now() + 60000;
    while (Date.now() < restartDeadline) {
      const restartedHovers = await vscode.commands.executeCommand(
        "vscode.executeHoverProvider", mainDocument.uri, positionAt(mainDocument.getText(), "total == 999"));
      if (hoverTextFrom(restartedHovers).includes("total")) restarted = true;
      const secondHovers = await vscode.commands.executeCommand(
        "vscode.executeHoverProvider", secondDocument.uri, secondHoverPosition);
      if (hoverTextFrom(secondHovers).includes("secondValue")) restartedSecond = true;
      if (restarted && restartedSecond) break;
      await delay(500);
    }
    assert.ok(restarted && restartedSecond,
      "hover did not recover for both roots after a compilerPath change");
    report.restarted = true;
    const activeModule = name => {
      const target = path.join(extension.extensionPath, name).toLowerCase();
      const key = Object.keys(require.cache).find(file => file.toLowerCase() === target);
      assert.ok(key, target);
      return require.cache[key].exports;
    };
    const { LspManager } = activeModule("src/lsp/client.js");
    const restart = LspManager.prototype.restart;
    let manager;
    LspManager.prototype.restart = function (...args) {
      manager = this;
      return restart.apply(this, args);
    };
    await vscode.window.showTextDocument(secondDocument);
    try {
      assert.ok(await vscode.commands.executeCommand("meo.restartLsp"));
    } finally {
      LspManager.prototype.restart = restart;
    }
    const entry = doc => manager.clients.get(manager.key(manager.rootForDocument(doc)));
    const first = entry(mainDocument);
    const second = entry(secondDocument);
    assert.ok(first && second && first !== second);
    assert.ok(manager.status.text.includes("2 ready"), manager.status.text);
    assert.ok(await vscode.commands.executeCommand("meo.check"));
    assert.ok(await vscode.commands.executeCommand("meo.build"));
    const binary = path.join(path.dirname(secondMainPath), "..", "..", "build",
      process.platform === "win32" ? "lsp_editor.exe" : "lsp_editor");
    const built = fs.readFileSync(binary);
    assert.ok(built.length > 0);
    const testDir = path.join(path.dirname(secondMainPath), "..", "lsp_editor_test");
    fs.mkdirSync(testDir);
    fs.writeFileSync(path.join(testDir, "main.meo"),
      "module lsp_editor_test;\npublic bool test_ok() { return true; }\n");
    assert.ok(await vscode.commands.executeCommand("meo.test"));
    const interactive = [
      "module lsp_editor;", "import std.console as io;", "import std.process as p;",
      "void main() {", "    p.setExitCode(9);",
      "    if (p.argumentCount() != 3) { return; }",
      "    if (p.argumentAt(0) != \"two words\") { return; }",
      "    if (p.argumentAt(1) != \"B\u00ecnh\") { return; }",
      "    if (p.argumentAt(2) != \"\") { return; }",
      "    io.LineResult line = io.readLine(); if (line.available && line.value == \"terminal input\") { p.setExitCode(0); }", "}",
    ].join("\n");
    const replaceSecond = async text => {
      const edits = new vscode.WorkspaceEdit();
      edits.replace(secondDocument.uri, new vscode.Range(0, 0, secondDocument.lineCount, 0), text);
      assert.ok(await vscode.workspace.applyEdit(edits));
      assert.ok(await secondDocument.save());
    };
    await replaceSecond("module lsp_editor;\nvoid main() { missing(); }\n");
    assert.strictEqual(await vscode.commands.executeCommand("meo.check"), false);
    await waitForDiagnostics(secondDocument.uri, diagnostics => diagnostics.some(d =>
      d.source === "Meo CLI" && d.range.start.line === 1 && d.message.includes("missing")),
      5000, "CLI diagnostic link");
    assert.strictEqual(await vscode.commands.executeCommand("meo.build"), false);
    assert.ok(fs.readFileSync(binary).equals(built), "failed build replaced the executable");
    stage("rejected-build-preserved");
    await replaceSecond(interactive);
    await vscode.workspace.getConfiguration("meo").update("programArgs",
      ["two words", "B\u00ecnh", ""], vscode.ConfigurationTarget.Global);
    assert.ok(await vscode.commands.executeCommand("meo.check"));
    stage("terminal-run");
    let terminal;
    const listener = vscode.window.onDidOpenTerminal(t => {
      if (t.name === "Meo Run") terminal = t;
    });
    try {
      assert.ok(await vscode.commands.executeCommand("meo.run"));
      await until(() => terminal, "no terminal");
      await terminal.processId;
      terminal.sendText("terminal input");
      await until(() => terminal.exitStatus, "terminal input timed out");
      assert.strictEqual(terminal.exitStatus.code, 0);
    } finally {
      terminal?.dispose();
      listener.dispose();
    }
    await replaceSecond(secondMainText);
    await vscode.window.showTextDocument(secondDocument);
    stage("commands-ok");
    const contractFile = process.env.MEO_SOURCE_CONTRACT_CASES;
    if (contractFile) {
      const cases = JSON.parse(fs.readFileSync(contractFile, "utf8"));
      await vscode.window.showTextDocument(secondDocument);
      assert.ok(await vscode.commands.executeCommand("meo.build"));
      const previousImage = fs.readFileSync(binary);
      for (const item of cases) {
        await replaceSecond(secondMainText);
        assert.ok(await vscode.commands.executeCommand("meo.check"));
        await waitForDiagnostics(secondDocument.uri, d => !d.length, 10000, item.name + " clean baseline");
        const edit = new vscode.WorkspaceEdit();
        edit.replace(secondDocument.uri, new vscode.Range(0, 0, secondDocument.lineCount, 0), item.source);
        assert.ok(await vscode.workspace.applyEdit(edit));
        assert.ok(secondDocument.isDirty, "source-contract feedback must precede saving");
        await waitForDiagnostics(secondDocument.uri, d => d.some(row =>
          row.message.includes(item.error) && row.range.start.line === 1), 10000, item.name);
        stage("source-contract-diagnostic", { sourceContract: item.name });
        assert.ok(await secondDocument.save());
        assert.strictEqual(await vscode.commands.executeCommand("meo.check"), false, item.name);
        assert.strictEqual(await vscode.commands.executeCommand("meo.build"), false, item.name);
        assert.ok(fs.readFileSync(binary).equals(previousImage), item.name + " replaced prior image");
      }
      await replaceSecond(secondMainText);
      assert.ok(await vscode.commands.executeCommand("meo.check"));
      await waitForDiagnostics(secondDocument.uri, d => !d.length, 10000, "source-contract repair");
      report.sourceContracts = cases.length;
      stage("source-contracts-ok");
    }
    const accessModule = /^module\s+(\w+);/.exec(secondMainText)[1];
    const projection = `module ${accessModule};
class Person { int64 number; }
void show(weak Person person) {}
void main() {
    own Person person = new Person();
    weak Person observer = &person;
    show(&person);
}`;
    await replaceSecond(projection.replace("show(&person)", "show(&observer)"));
    await waitForDiagnostics(secondDocument.uri,
      items => items.some(item => item.message.includes("'&' requires a strong owner")),
      10000, "reject projection of an observer");
    await replaceSecond(projection);
    await waitForDiagnostics(secondDocument.uri, items => !items.length, 10000, "projection repair");
    assert.ok(await vscode.commands.executeCommand("meo.check"));
    const accessHead = `module ${accessModule};
class Base { protected int64 guardedValue; protected int64 secret(){return 1;} int64 open(){return 2;} }
class Derived extends Base { void probe(weak Base baseView, weak Derived derived){`;
    const accessTail = "; }} void main(){}";
    const semanticKinds = [vscode.CompletionItemKind.Method, vscode.CompletionItemKind.Function,
      vscode.CompletionItemKind.Field];
    for (const [fragment, expected] of [["baseView?.|", ["open"]],
      ["derived?.|", ["guardedValue", "open", "probe", "secret"]],
      ["super?.|", ["open", "secret"]]]) {
      const marked = accessHead + fragment + accessTail;
      await replaceSecond(marked.replace("|", ""));
      let names = [];
      for (let attempt = 0; attempt < 60; attempt++) {
        const result = await vscode.commands.executeCommand("vscode.executeCompletionItemProvider",
          secondDocument.uri, secondDocument.positionAt(marked.indexOf("|")));
        names = (result?.items || []).filter(item => semanticKinds.includes(item.kind)).map(item => item.label).sort();
        if (names.length) break;
        await delay(50);
      }
      assert.deepStrictEqual(names, expected, "receiver access: " + fragment);
    }
    for (const [receiver, available] of [["baseView", false], ["derived", true]]) {
      const marked = accessHead + receiver + "?.secret(|)" + accessTail;
      await replaceSecond(marked.replace("|", ""));
      await waitForDiagnostics(secondDocument.uri,
        diagnostics => available ? !diagnostics.length : diagnostics.some(item => item.message.includes("protected")),
        10000, "receiver signature source: " + receiver);
      let result;
      for (let attempt = 0; attempt < 60; attempt++) {
        result = await vscode.commands.executeCommand("vscode.executeSignatureHelpProvider",
          secondDocument.uri, secondDocument.positionAt(marked.indexOf("|")));
        if (!available || result?.signatures?.length) break;
        await delay(50);
      }
      assert.strictEqual(!!result?.signatures?.length, available, "receiver signature: " + receiver);
    }
    await replaceSecond(secondMainText);
    assert.ok(await vscode.commands.executeCommand("meo.check"));
    report.receiverAccess = true;
    stage("receiver-access-ok");
    async function until(predicate, label) {
      for (let attempt = 0; attempt < 100; attempt++) {
        if (predicate()) return;
        await delay(100);
      }
      assert.fail(label);
    }
    const old = second.client.connection;
    old.child.kill();
    await until(() => entry(secondDocument) !== second &&
      entry(secondDocument)?.client.initialized, "no automatic recovery");
    assert.strictEqual(entry(mainDocument), first);
    assert.ok(old.exited && !old.pending.size && !second.client.watchers.size);
    const recovered = entry(secondDocument).client.connection;
    recovered.child.kill();
    await until(() => manager.failed.size === 1, "retry was not bounded");
    assert.strictEqual(entry(mainDocument), first);
    assert.ok(!entry(secondDocument));
    assert.ok(await vscode.commands.executeCommand("meo.restartLsp"));
    const after = entry(secondDocument).client.connection;
    const tabs = vscode.window.tabGroups.all.flatMap(group => group.tabs)
      .filter(tab => tab.input?.uri?.fsPath === secondDocument.uri.fsPath);
    assert.ok(tabs.length && await vscode.window.tabGroups.close(tabs));
    stage("closed-tab", { openFiles: manager.documents(second.client.root).map(doc => doc.fileName) });
    await until(() => after.exited, "last-file close retained a language server");
    assert.strictEqual(entry(mainDocument), first);
    const settings = vscode.workspace.getConfiguration("meo");
    await settings.update("compilerPath", path.dirname(compiler), vscode.ConfigurationTarget.Global);
    await until(() => !manager.clients.size && manager.failed.size > 0, "bad compiler accepted");
    await settings.update("compilerPath", compiler, vscode.ConfigurationTarget.Global);
    await until(() => entry(mainDocument)?.client.initialized, "failed-start recovery");
    const folderEntry = await manager.ensureRoot(second.client.root);
    const indexed = await folderEntry.client.request("workspace/symbol", { query: "add" });
    assert.ok(indexed.some(item => item.name === "add"));
    const removedConnection = folderEntry.client.connection;
    manager.foldersChanged([{ uri: vscode.Uri.file(second.client.root) }]);
    await until(() => removedConnection.exited, "folder removal retained a server");
    assert.ok(!folderEntry.client.watchers.size && !removedConnection.pending.size);
    const finalConnection = entry(mainDocument).client.connection;
    await activeModule("extension.js").deactivate();
    assert.ok(finalConnection.exited && !finalConnection.pending.size);
    assert.ok(!manager.clients.size && !manager.stopping.size);
    stage("lifecycle-ok");
    report.ok = true;
    stage("lsp-extension-host-passed");
    writeReport(reportPath, report);
  } catch (error) {
    report.error = error && error.stack ? error.stack : String(error);
    writeReport(reportPath, report);
    throw error;
  }
}


exports.run = run;
