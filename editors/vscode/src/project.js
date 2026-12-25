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
  for (;;) {
    if (fs.existsSync(path.join(current, "meo.toml"))) return current;
    const parent = path.dirname(current);
    if (parent === current) return undefined;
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

function resolveCompilerPath(compiler, root) {
  if (compiler.includes("/") || compiler.includes("\\")) {
    const candidate = path.isAbsolute(compiler)
      ? compiler : path.resolve(root || process.cwd(), compiler);
    return fs.existsSync(candidate) ? candidate : undefined;
  }
  for (const directory of (process.env.PATH || "").split(path.delimiter)) {
    if (!directory) continue;
    const direct = path.join(directory, compiler);
    if (fs.existsSync(direct)) return direct;
    if (process.platform === "win32" && !path.extname(compiler)) {
      for (const suffix of (process.env.PATHEXT || ".EXE;.CMD;.BAT;.COM")
        .split(";").filter(Boolean)) {
        const candidate = path.join(directory, compiler + suffix);
        if (fs.existsSync(candidate)) return candidate;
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
  }
  const folders = vscode.workspace.workspaceFolders || [];
  const projects = folders.filter(folder => folder.uri &&
    fs.existsSync(path.join(folder.uri.fsPath, "meo.toml")));
  if (projects.length === 1) {
    return { root: projects[0].uri.fsPath, sourceFile: null };
  }
  return null;
}


module.exports = {
  findProjectRoot,
  getCompilerPath,
  resolveCompilerPath,
  compilerAvailable,
  activeProject,
};
