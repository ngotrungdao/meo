"use strict";
const assert = require("assert");
const fs = require("fs");
const path = require("path");
const { pathToFileURL } = require("url");
const tool = path.resolve(process.argv[2]), root = path.resolve(process.argv[3]);
const project = require("../../../editors/vscode/src/project");
const meow = require("../../../editors/vscode/src/meow");
const { LspClient } = require("../../../editors/vscode/src/lsp/client");
const { registerDebug } = require("../../../editors/vscode/src/debug");

async function main() {
  let provider, factory;
  const source = path.join(root, "src/owned/main.meo");
  const document = { uri: uri(source), languageId: "meo", version: 1, getText: () => fs.readFileSync(source, "utf8") };
  function uri(file) { return { scheme: "file", fsPath: path.resolve(file), toString: () => pathToFileURL(path.resolve(file)).href }; }
  const channel = { append() {}, appendLine() {} };
  const vscode = {
    Uri: { file: uri },
    workspace: {
      textDocuments: [], workspaceFolders: [{ uri: uri(root) }],
      getConfiguration(section) { return { get(key, fallback) {
        if (section === "meow" && key === "executablePath") return tool;
        if (key === "compilerPath") return "/wrong-meo-must-not-be-used";
        return fallback;
      } }; },
    },
    window: { activeTextEditor: { document }, showErrorMessage(message) { throw new Error(message); } },
    debug: {
      registerDebugConfigurationProvider(_type, value) { provider = value; },
      registerDebugAdapterDescriptorFactory(_type, value) { factory = value; },
    },
    DebugAdapterExecutable: class { constructor(command, args, options) { Object.assign(this, { command, args, options }); } },
  };
  assert.equal(project.findProjectRoot(source), root);
  assert.equal(project.getProjectCommand(vscode, root), tool);
  const info = await meow.describe(tool, root);
  assert.equal(path.resolve(info.projectRoot), root);
  registerDebug({ subscriptions: [] }, vscode, channel);
  const configuration = await provider.resolveDebugConfiguration(undefined, { type: "meo", request: "launch", projectRoot: root });
  const adapter = factory.createDebugAdapterDescriptor({ configuration });
  assert.equal(adapter.command, tool);
  assert.deepEqual(adapter.args, ["debug", "--dap"]);
  assert.equal(adapter.options.cwd, root);
  const client = new LspClient(vscode, root, tool, channel, {});
  try {
    await client.start(); client.openDocument(document);
    const symbols = await client.request("textDocument/documentSymbol", { textDocument: { uri: document.uri.toString() } });
    assert(Array.isArray(symbols) && symbols.some(item => item.name === "main"), JSON.stringify(symbols));
    assert.equal(path.resolve(client.backendRoot), path.resolve(info.backendRoot));
  } finally { await client.stop(); }
  console.log("PASS VS Code Meow root/tool selection, verified project response, DAP factory and original-source LSP");
}
main().catch(error => { console.error(error.stack); process.exitCode = 1; });
