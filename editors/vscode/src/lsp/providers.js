"use strict";


function toRange(vscode, range) {
  const start = range && range.start ? range.start : { line: 0, character: 0 };
  const end = range && range.end ? range.end : start;
  return new vscode.Range(start.line || 0, start.character || 0,
    end.line || 0, end.character || 0);
}


function toLocation(vscode, location) {
  if (!location || typeof location.uri !== "string" || !location.range) return undefined;
  try {
    return new vscode.Location(vscode.Uri.parse(location.uri),
      toRange(vscode, location.range));
  } catch (_error) {
    return undefined;
  }
}


function makeDefinitionProvider(vscode, requestForDocument) {
  return {
    async provideDefinition(document, position, token) {
      const result = await requestForDocument(document, "textDocument/definition", {
        position: { line: position.line, character: position.character },
      }, token);
      if (!result) return undefined;
      const locations = (Array.isArray(result) ? result : [result])
        .map(item => toLocation(vscode, item)).filter(Boolean);
      return locations.length ? locations : undefined;
    },
  };
}


function makeHoverProvider(vscode, requestForDocument) {
  return {
    async provideHover(document, position, token) {
      const result = await requestForDocument(document, "textDocument/hover", {
        position: { line: position.line, character: position.character },
      }, token);
      if (!result || !result.contents) return undefined;
      const contents = typeof result.contents === "object" &&
        result.contents.value !== undefined ? result.contents.value : result.contents;
      const markdown = typeof vscode.MarkdownString === "function"
        ? new vscode.MarkdownString(String(contents)) : String(contents);
      const range = result.range ? toRange(vscode, result.range) : undefined;
      return new vscode.Hover(markdown, range);
    },
  };
}


function toDiagnostic(vscode, diagnostic) {
  const severity = vscode.DiagnosticSeverity || {};
  const map = { 1: severity.Error, 2: severity.Warning,
    3: severity.Information, 4: severity.Hint };
  const value = new vscode.Diagnostic(
    toRange(vscode, diagnostic.range), diagnostic.message || "",
    map[diagnostic.severity] !== undefined ? map[diagnostic.severity] : severity.Error);
  if (diagnostic.source !== undefined) value.source = diagnostic.source;
  if (diagnostic.code !== undefined) value.code = diagnostic.code;
  if (Array.isArray(diagnostic.relatedInformation) &&
      typeof vscode.DiagnosticRelatedInformation === "function" &&
      typeof vscode.Location === "function") {
    value.relatedInformation = diagnostic.relatedInformation.map(item => {
      const location = item && item.location;
      if (!location || typeof location.uri !== "string") return undefined;
      try {
        return new vscode.DiagnosticRelatedInformation(
          new vscode.Location(vscode.Uri.parse(location.uri),
            toRange(vscode, location.range)), item.message || "");
      } catch (_error) {
        return undefined;
      }
    }).filter(Boolean);
  }
  return value;
}


function makeSymbolProvider(vscode, request) {
  return {
    async provideDocumentSymbols(document, token) {
      const items = await request(document, "textDocument/documentSymbol", {}, token);
      if (!Array.isArray(items)) return undefined;
      return items.map(item => new vscode.SymbolInformation(
        item.name, item.kind - 1, item.containerName || "",
        toLocation(vscode, item.location)));
    },
  };
}

function makeReferenceProvider(vscode, request) {
  return {
    async provideReferences(document, position, context, token) {
      const items = await request(document, "textDocument/references", {
        position: { line: position.line, character: position.character },
        context: { includeDeclaration: context.includeDeclaration },
      }, token);
      return Array.isArray(items) ? items.map(i => toLocation(vscode, i)).filter(Boolean) : undefined;
    },
  };
}

function makeHighlightProvider(vscode, request) {
  return {
    async provideDocumentHighlights(document, position, token) {
      const items = await request(document, "textDocument/documentHighlight", {
        position: { line: position.line, character: position.character },
      }, token);
      return Array.isArray(items) ? items.map(i =>
        new vscode.DocumentHighlight(toRange(vscode, i.range), vscode.DocumentHighlightKind.Text))
        : undefined;
    },
  };
}

function makeCompletionProvider(vscode, request) {
  return {
    async provideCompletionItems(document, position, token) {
      const result = await request(document, "textDocument/completion", {
        position: { line: position.line, character: position.character },
      }, token);
      if (!Array.isArray(result?.items)) return undefined;
      const items = result.items.map(value => {
        const item = new vscode.CompletionItem(value.label, value.kind - 1);
        item.detail = value.detail;
        item.insertText = value.textEdit.newText;
        item.range = toRange(vscode, value.textEdit.range);
        return item;
      });
      return new vscode.CompletionList(items, result.isIncomplete);
    },
  };
}

function makeSignatureProvider(vscode, request) {
  return {
    async provideSignatureHelp(document, position, token) {
      const result = await request(document, "textDocument/signatureHelp", {
        position: { line: position.line, character: position.character },
      }, token);
      if (!result?.signatures?.length) return undefined;
      const help = new vscode.SignatureHelp();
      help.activeSignature = result.activeSignature;
      help.activeParameter = result.activeParameter;
      help.signatures = result.signatures.map(value => {
        const signature = new vscode.SignatureInformation(value.label);
        signature.parameters = value.parameters.map(p => new vscode.ParameterInformation(p.label));
        signature.activeParameter = value.activeParameter;
        return signature;
      });
      return help;
    },
  };
}

function makeRenameProvider(vscode, request) {
  return {
    async prepareRename(document, position, token) {
      const result = await request(document, "textDocument/prepareRename", {
        position: { line: position.line, character: position.character },
      }, token);
      if (!result || token.isCancellationRequested) return undefined;
      const range = toRange(vscode, result.range);
      if (document.getText(range) !== result.placeholder)
        throw new Error("The symbol changed. Retry rename.");
      return { range, placeholder: result.placeholder };
    },

    async provideRenameEdits(document, position, newName, token) {
      const result = await request(document, "textDocument/rename", {
        position: { line: position.line, character: position.character }, newName,
      }, token);
      if (!result || token.isCancellationRequested) return undefined;
      const workspaceEdit = new vscode.WorkspaceEdit();
      for (const change of result.documentChanges) {
        const { uri, version } = change.textDocument;
        const target = vscode.Uri.parse(uri);
        const open = vscode.workspace.textDocuments.find(doc =>
          !doc.isClosed && doc.uri.toString() === target.toString());
        if (version === null ? open?.isDirty : open?.version !== version)
          throw new Error("A source file changed. Retry rename.");
        for (const edit of change.edits) {
          workspaceEdit.replace(target, toRange(vscode, edit.range), edit.newText, {
            needsConfirmation: true, label: "Rename to " + newName,
          });
        }
      }
      return workspaceEdit;
    },
  };
}

// Wire order matches meo_lsp_token_options. Only the compiler classifies names.
const tokenTypes = ["namespace", "class", "interface", "struct", "enum", "enumMember",
  "function", "method", "property", "parameter", "variable", "label", "type"];

function wireRange(range) {
  const position = p => ({ line: p.line, character: p.character });
  return { start: position(range.start), end: position(range.end) };
}

function makePresentationProvider(vscode, request) {
  return {
    async provideDocumentSemanticTokens(document, token) {
      const reply = await request(document, "textDocument/semanticTokens/full", {}, token);
      if (Array.isArray(reply?.data) && !token.isCancellationRequested)
        return new vscode.SemanticTokens(Uint32Array.from(reply.data));
    },
    async provideInlayHints(document, range, token) {
      const hints = await request(document, "textDocument/inlayHint", { range: wireRange(range) }, token);
      if (!Array.isArray(hints) || token.isCancellationRequested) return [];
      return hints.map(item => new vscode.InlayHint(
        new vscode.Position(item.position.line, item.position.character), item.label, vscode.InlayHintKind.Type));
    },
    async provideDocumentFormattingEdits(document, options, token) {
      const edits = await request(document, "textDocument/formatting", { options }, token);
      if (!Array.isArray(edits) || token.isCancellationRequested) return [];
      return edits.map(edit => vscode.TextEdit.replace(toRange(vscode, edit.range), edit.newText));
    },
    async provideCodeActions(document, range, context, token) {
      const diagnostics = context.diagnostics.filter(d => d.source === "meo").map(d => ({
        range: wireRange(d.range), code: d.code, source: d.source, message: d.message,
      }));
      if (!diagnostics.length) return [];
      const items = await request(document, "textDocument/codeAction", {
        range: wireRange(range), context: { diagnostics },
      }, token);
      if (!Array.isArray(items) || token.isCancellationRequested) return [];
      const actions = [];
      for (const item of items) {
        const changes = item.edit?.documentChanges;
        if (changes?.length !== 1) continue;
        const change = changes[0];
        if (change.textDocument.uri !== document.uri.toString() ||
            change.textDocument.version !== document.version) continue;
        const action = new vscode.CodeAction(item.title, vscode.CodeActionKind.QuickFix);
        action.edit = new vscode.WorkspaceEdit();
        for (const edit of change.edits)
          action.edit.replace(document.uri, toRange(vscode, edit.range), edit.newText,
            { needsConfirmation: true, label: item.title });
        actions.push(action);
      }
      return actions;
    },
  };
}

module.exports = {
  makePresentationProvider, tokenTypes,
  makeRenameProvider,
  makeCompletionProvider,
  makeSignatureProvider,
  makeReferenceProvider,
  makeHighlightProvider,
  toLocation,
  makeSymbolProvider,
  makeDefinitionProvider,
  makeHoverProvider,
  toDiagnostic,
  toRange,
};
