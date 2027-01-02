"use strict";

// Exercise the installed provider API with decisions supplied by a fake LSP.
const assert = require("node:assert/strict");
const providers = require("../../../editors/vscode/src/lsp/providers.js");
const vscode = {
  Range: class {},
  CompletionItem: class { constructor(label) { this.label = label; } },
  CompletionList: class { constructor(items) { this.items = items; } },
};
async function check(api) {
  const labels = ["value", "_private", "own", "name"];
  const pos = { line: 1, character: 2 };
  const items = labels.map(label => ({ label, kind: 1, textEdit: { newText: label } }));
  const completion = api.makeCompletionProvider(vscode, async (_, method) => {
    assert.equal(method, "textDocument/completion");
    return { items };
  });
  const result = await completion.provideCompletionItems({}, pos, {});
  assert.deepEqual(result.items.map(i => i.label), labels, "editor filtered server members");
  const names = [];
  const rename = api.makeRenameProvider(vscode, async (_, method, args) => {
    assert.equal(method, "textDocument/rename");
    names.push(args.newName);
    return null;
  });
  for (const name of labels) await rename.provideRenameEdits({}, pos, name, {});
  assert.deepEqual(names, labels, "editor filtered rename inputs");
}
async function main() {
  await check(providers);
  await assert.rejects(check({
    ...providers,
    makeCompletionProvider(v, request) {
      return providers.makeCompletionProvider(v, async (...args) => {
        const result = await request(...args);
        return { items: result.items.filter(i => i.label !== "value") };
      });
    },
  }), /editor filtered server members/);
  console.log("PASS provider delegation and editor-only filter control");
}
main().catch(error => { console.error(error); process.exitCode = 1; });
