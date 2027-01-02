"use strict";

const fs = require("fs");
const path = require("path");


function findProjectRoot(startPath) {
  let current = startPath;
  try {
    if (fs.statSync(current).isFile()) current = path.dirname(current);
  } catch (_error) {
    current = path.dirname(current);
  }
  let nearestMeo;
  for (;;) {
    if (fs.existsSync(path.join(current, "meow.toml"))) return current;
    if (!nearestMeo && fs.existsSync(path.join(current, "meo.toml"))) nearestMeo = current;
    const parent = path.dirname(current);
    if (parent === current) return nearestMeo;
    current = parent;
  }
}


function getCompilerPath(vscode) {
  const configuration = vscode.workspace.getConfiguration("meo");
  const configured = configuration && typeof configuration.get === "function"
    ? configuration.get("compilerPath", "meo") : "meo";
  return typeof configured === "string" && configured.trim()
    ? configured.trim() : "meo";
}

function getProjectCommand(vscode, root) {
  return require("./meow").executable(vscode, root, getCompilerPath(vscode));
}

function executableFile(candidate) {
  try {
    if (!fs.statSync(candidate).isFile()) return false;
    fs.accessSync(candidate, fs.constants.X_OK);
    return true;
  } catch { return false; }
}

function resolveCompilerPath(compiler, root) {
  if (compiler.includes("/") || compiler.includes("\\")) {
    const candidate = path.isAbsolute(compiler)
      ? compiler : path.resolve(root || process.cwd(), compiler);
    return executableFile(candidate) ? candidate : undefined;
  }
  for (const directory of (process.env.PATH || "").split(path.delimiter)) {
    if (!directory) continue;
    const direct = path.join(directory, compiler);
    if (executableFile(direct)) return direct;
    if (process.platform === "win32" && !path.extname(compiler)) {
      for (const suffix of (process.env.PATHEXT || ".EXE;.CMD;.BAT;.COM")
        .split(";").filter(Boolean)) {
        const candidate = path.join(directory, compiler + suffix);
        if (executableFile(candidate)) return candidate;
      }
    }
  }
  return undefined;
}


function compilerAvailable(compiler, root) {
  return Boolean(resolveCompilerPath(compiler, root));
}



function activeProject(vscode) {
  const editor = vscode.window.activeTextEditor;
  if (editor && editor.document && editor.document.uri &&
      typeof editor.document.uri.fsPath === "string") {
    const root = findProjectRoot(editor.document.uri.fsPath);
    if (root) return { root, sourceFile: editor.document.uri.fsPath };
    return null;
  }
  const folders = vscode.workspace.workspaceFolders || [];
  const projects = folders.filter(folder => folder.uri &&
    (fs.existsSync(path.join(folder.uri.fsPath, "meo.toml")) || fs.existsSync(path.join(folder.uri.fsPath, "meow.toml"))));
  if (projects.length === 1) {
    return { root: projects[0].uri.fsPath, sourceFile: null };
  }
  return null;
}


function programArgs(vscode, root, override) {
  const values = override ?? vscode.workspace.getConfiguration("meo", vscode.Uri.file(root))
    .get("programArgs", []);
  if (!Array.isArray(values) || !values.every(value =>
    typeof value === "string" && !value.includes("\0"))) {
    vscode.window.showErrorMessage("Meo program arguments must be an array of strings without NUL.");
    return undefined;
  }
  return values.length ? ["--", ...values] : [];
}

async function saveProject(vscode, root) {
  const dirty = () => (vscode.workspace.textDocuments || []).filter(doc => {
    if (!doc.isDirty || doc.uri.scheme !== "file") return false;
    const owner = findProjectRoot(doc.uri.fsPath);
    return owner && path.relative(root, owner) === "";
  });
  const files = dirty();
  if (!files.length) return true;
  const choice = await vscode.window.showWarningMessage(
    "Save " + files.length + " changed file(s) in " + root + " before continuing?",
    { modal: true }, "Save");
  if (choice !== "Save") return false;
  try {
    for (const file of files) {
      if (file.isDirty && !await file.save()) throw new Error(file.uri.fsPath);
    }
    if (dirty().length) throw new Error("Project files still have unsaved changes.");
    return true;
  } catch (error) {
    vscode.window.showErrorMessage("Meo cancelled because saving failed: " + error.message);
    return false;
  }
}

module.exports = {
  getProjectCommand,
  saveProject,
  programArgs,
  findProjectRoot,
  getCompilerPath,
  resolveCompilerPath,
  compilerAvailable,
  activeProject,
};
