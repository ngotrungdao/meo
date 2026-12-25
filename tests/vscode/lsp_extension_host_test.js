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

    const hoverPosition = positionAt(mainText, "v_total == 999");
    const hovers = await vscode.commands.executeCommand(
      "vscode.executeHoverProvider", mainDocument.uri, hoverPosition);
    assert.ok(Array.isArray(hovers) && hovers.length,
      "hover provider returned no result");
    const hoverText = hoverTextFrom(hovers);
    assert.ok(hoverText.includes("int64") && hoverText.includes("v_total") &&
      hoverText.includes("local"), "hover did not show typed local information: " + hoverText);
    report.hover = hoverText.slice(0, 500);
    stage("hover-ok", { hover: report.hover });

    const brokenText = "module lsp_editor;\nvoid main() {\n" +
      "    int64 v_bad = missing_value;\n}\n";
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
    assert.ok(hoverAgainText.includes("v_total"),
      "hover stopped working after the document was restored: " +
      JSON.stringify(hoverAgain));
    report.cleared = true;
    const secondMainText = fs.readFileSync(secondMainPath, "utf8");
    const secondHelperText = fs.readFileSync(secondHelperPath, "utf8");
    const secondDocument = await vscode.workspace.openTextDocument(
      vscode.Uri.file(secondMainPath));
    await vscode.window.showTextDocument(secondDocument, { preview: false });
    const secondHoverPosition = positionAt(secondMainText, "v_second == 999");
    let secondHoverText = "";
    const secondHoverDeadline = Date.now() + 60000;
    while (Date.now() < secondHoverDeadline) {
      secondHoverText = hoverTextFrom(await vscode.commands.executeCommand(
        "vscode.executeHoverProvider", secondDocument.uri, secondHoverPosition));
      if (secondHoverText.includes("v_second")) break;
      await delay(300);
    }
    assert.ok(secondHoverText.includes("v_second") &&
      secondHoverText.includes("int64"),
      "second project root did not get typed hover: " + secondHoverText);
    const secondDefinition = await vscode.commands.executeCommand(
      "vscode.executeDefinitionProvider", secondDocument.uri,
      positionAt(secondMainText, "double_value(5)"));
    assert.ok(Array.isArray(secondDefinition) && secondDefinition.length &&
      path.resolve(secondDefinition[0].uri.fsPath).toLowerCase() ===
      path.resolve(secondHelperPath).toLowerCase(),
      "multi-root definition did not reach the second project helper");
    assert.strictEqual(secondDefinition[0].range.start.line,
      secondHelperText.split(/\r?\n/u).findIndex(line => line.includes("int64 double_value")),
      "multi-root definition returned the wrong declaration");
    report.multiRoot = true;
    stage("multi-root-ok");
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
        "vscode.executeHoverProvider", mainDocument.uri, hoverPosition);
      if (hoverTextFrom(restartedHovers).includes("v_total")) restarted = true;
      const secondHovers = await vscode.commands.executeCommand(
        "vscode.executeHoverProvider", secondDocument.uri, secondHoverPosition);
      if (hoverTextFrom(secondHovers).includes("v_second")) restartedSecond = true;
      if (restarted && restartedSecond) break;
      await delay(500);
    }
    assert.ok(restarted && restartedSecond,
      "hover did not recover for both roots after a compilerPath change");
    report.restarted = true;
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
