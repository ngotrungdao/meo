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
    async provideDefinition(document, position) {
      const result = await requestForDocument(document, "textDocument/definition", {
        position: { line: position.line, character: position.character },
      });
      if (!result) return undefined;
      const locations = (Array.isArray(result) ? result : [result])
        .map(item => toLocation(vscode, item)).filter(Boolean);
      return locations.length ? locations : undefined;
    },
  };
}


function makeHoverProvider(vscode, requestForDocument) {
  return {
    async provideHover(document, position) {
      const result = await requestForDocument(document, "textDocument/hover", {
        position: { line: position.line, character: position.character },
      });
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


module.exports = {
  makeDefinitionProvider,
  makeHoverProvider,
  toDiagnostic,
  toRange,
};
