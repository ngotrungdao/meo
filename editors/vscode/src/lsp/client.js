"use strict";

const path = require("path");
const { JsonRpcConnection } = require("./rpc");
const {
  getCompilerPath,
  resolveCompilerPath,
  findProjectRoot,
} = require("../project");
const { reportFailure } = require("../feedback");
const {
  makeDefinitionProvider,
  makeHoverProvider,
  toDiagnostic,
} = require("./providers");


class LspClient {
  constructor(vscode, root, command, channel, handlers) {
    this.vscode = vscode;
    this.root = root;
    this.command = command;
    this.channel = channel;
    this.handlers = handlers || {};
    this.documents = new Map();
    this.initialized = false;
    this.connection = null;
  }

  async start() {
    const rootUri = this.vscode.Uri.file(this.root).toString();
    this.connection = new JsonRpcConnection({
      command: this.command,
      args: ["lsp", "--stdio"],
      cwd: this.root,
      onNotification: (method, params) => {
        if (method === "textDocument/publishDiagnostics" && this.handlers.onDiagnostics)
          this.handlers.onDiagnostics(params);
      },
      onStderr: text => this.channel.append(text),
      onError: error => {
        if (this.handlers.onError) this.handlers.onError(error);
      },
    });
    try {
      await this.connection.request("initialize", {
        processId: process.pid,
        rootUri,
        capabilities: {},
        workspaceFolders: [{ uri: rootUri, name: path.basename(this.root) }],
      }, 15000);
      this.initialized = true;
      this.connection.notify("initialized", {});
    } catch (error) {
      try { await this.connection.close(500); } catch (_ignored) {}
      throw error;
    }
  }

  openDocument(document) {
    if (!this.initialized || !document || !document.uri) return;
    const uri = document.uri.toString();
    if (this.documents.has(uri)) return;
    this.documents.set(uri, document.version);
    this.connection.notify("textDocument/didOpen", {
      textDocument: {
        uri, languageId: document.languageId || "meo",
        version: document.version, text: document.getText(),
      },
    });
  }

  changeDocument(document) {
    if (!this.initialized || !document || !document.uri) return;
    const uri = document.uri.toString();
    if (!this.documents.has(uri)) {
      this.openDocument(document);
      return;
    }
    this.documents.set(uri, document.version);
    this.connection.notify("textDocument/didChange", {
      textDocument: { uri, version: document.version },
      contentChanges: [{ text: document.getText() }],
    });
  }

  saveDocument(document) {
    if (!this.initialized || !document || !document.uri) return;
    const uri = document.uri.toString();
    if (!this.documents.has(uri)) return;
    this.connection.notify("textDocument/didSave", {
      textDocument: { uri }, text: document.getText(),
    });
  }

  closeDocument(document) {
    if (!this.initialized || !document || !document.uri) return;
    const uri = document.uri.toString();
    if (!this.documents.delete(uri)) return;
    this.connection.notify("textDocument/didClose", { textDocument: { uri } });
  }

  request(method, params) {
    if (!this.connection) return Promise.reject(new Error("language server is not started"));
    return this.connection.request(method, params);
  }

  async stop() {
    if (!this.connection) return;
    const connection = this.connection;
    this.connection = null;
    this.initialized = false;
    this.documents.clear();
    try {
      await Promise.race([
        connection.request("shutdown", null, 700),
        new Promise(resolve => setTimeout(resolve, 800)),
      ]);
      connection.notify("exit", null);
    } catch (_error) {
      try { connection.notify("exit", null); } catch (_ignored) {}
    }
    await connection.close(800);
  }
}


class LspManager {
  constructor(vscode, channel, collection) {
    this.vscode = vscode;
    this.channel = channel;
    this.collection = collection;
    this.clients = new Map();
    this.failed = new Map();
    this.lastVersions = new Map();
    this.disposed = false;
  }

  isMeoDocument(document) {
    if (!document || !document.uri || typeof document.uri.fsPath !== "string")
      return false;
    return document.languageId === "meo" || /\.meo$/iu.test(document.uri.fsPath);
  }

  rootForDocument(document) {
    const fsPath = document && document.uri && document.uri.fsPath;
    if (typeof fsPath !== "string" || !fsPath) return undefined;
    const project = findProjectRoot(fsPath);
    if (project) return project;
    const folder = this.vscode.workspace.getWorkspaceFolder
      ? this.vscode.workspace.getWorkspaceFolder(document.uri) : undefined;
    if (folder && folder.uri && folder.uri.fsPath) return folder.uri.fsPath;
    return path.dirname(fsPath);
  }

  key(root) {
    const resolved = path.resolve(root);
    return process.platform === "win32" ? resolved.toLowerCase() : resolved;
  }

  sameRoot(document, root) {
    const candidate = this.rootForDocument(document);
    return candidate !== undefined && this.key(candidate) === this.key(root);
  }

  failOnce(key, message, actions) {
    if (this.failed.has(key)) return;
    this.failed.set(key, true);
    reportFailure(this.vscode, this.channel, message, actions);
  }

  async ensureClient(document) {
    if (this.disposed) return undefined;
    const root = this.rootForDocument(document);
    if (!root) return undefined;
    const key = this.key(root);
    const existing = this.clients.get(key);
    if (existing) return existing.ready;
    if (this.failed.has(key)) return undefined;
    const configured = getCompilerPath(this.vscode);
    const compiler = resolveCompilerPath(configured, root);
    if (!compiler) {
      this.failOnce(key,
        `Meo: cannot find compiler '${configured}'. Install it or set meo.compilerPath.`,
        ["Open Settings", "Show Output"]);
      return undefined;
    }
    const client = new LspClient(this.vscode, root, compiler, this.channel, {
      onDiagnostics: params => this.handleDiagnostics(params),
      onError: error => this.channel.appendLine(
        "Meo language server: " + (error && error.message ? error.message : String(error))),
    });
    const entry = { client, root, ready: null };
    this.clients.set(key, entry);
    entry.ready = (async () => {
      try {
        await client.start();
      } catch (error) {
        this.clients.delete(key);
        if (!this.disposed) {
          this.failOnce(key,
            `Meo: language server failed to start using '${configured}': ` +
            (error && error.message ? error.message : String(error)),
            ["Show Output", "Open Settings"]);
        }
        try { await client.stop(); } catch (_ignored) {}
        return undefined;
      }
      if (this.disposed) {
        try { await client.stop(); } catch (_ignored) {}
        return undefined;
      }
      for (const open of this.vscode.workspace.textDocuments || [])
        if (this.isMeoDocument(open) && this.sameRoot(open, root))
          client.openDocument(open);
      return entry;
    })();
    return entry.ready;
  }

  async requestForDocument(document, method, params) {
    const entry = await this.ensureClient(document);
    if (!entry) return undefined;
    entry.client.openDocument(document);
    try {
      return await entry.client.request(method, {
        textDocument: { uri: document.uri.toString() },
        ...params,
      });
    } catch (error) {
      this.channel.appendLine(
        `Meo language server request '${method}' failed: ` +
        (error && error.message ? error.message : String(error)));
      return undefined;
    }
  }

  handleDiagnostics(params) {
    if (!params || typeof params.uri !== "string") return;
    const uriText = params.uri;
    const version = typeof params.version === "number" ? params.version : undefined;
    const open = (this.vscode.workspace.textDocuments || []).find(
      document => document.uri && document.uri.toString() === uriText);
    if (open && version !== undefined && version < open.version) return;
    const previous = this.lastVersions.get(uriText);
    if (version !== undefined && previous !== undefined && version < previous) return;
    if (version !== undefined) this.lastVersions.set(uriText, version);
    let uri;
    try { uri = this.vscode.Uri.parse(uriText); } catch (_error) { return; }
    const diagnostics = (params.diagnostics || [])
      .map(diagnostic => toDiagnostic(this.vscode, diagnostic));
    this.collection.set(uri, diagnostics);
  }

  open(document) {
    if (!this.isMeoDocument(document)) return;
    this.ensureClient(document).then(entry => {
      if (entry) entry.client.openDocument(document);
    });
  }

  change(document) {
    if (!this.isMeoDocument(document)) return;
    this.ensureClient(document).then(entry => {
      if (entry) entry.client.changeDocument(document);
    });
  }

  save(document) {
    if (!this.isMeoDocument(document)) return;
    const root = this.rootForDocument(document);
    if (!root) return;
    const entry = this.clients.get(this.key(root));
    if (!entry) return;
    entry.ready.then(ready => { if (ready) ready.client.saveDocument(document); });
  }

  close(document) {
    if (!this.isMeoDocument(document)) return;
    const root = this.rootForDocument(document);
    if (root) {
      const entry = this.clients.get(this.key(root));
      if (entry)
        entry.ready.then(ready => { if (ready) ready.client.closeDocument(document); });
    }
    const uri = document.uri.toString();
    this.lastVersions.delete(uri);
    if (this.collection.delete) this.collection.delete(document.uri);
    else this.collection.set(document.uri, []);
  }

  async restartAll() {
    if (this.disposed) return;
    const old = Array.from(this.clients.values());
    this.clients.clear();
    this.failed.clear();
    this.lastVersions.clear();
    this.collection.clear();
    await Promise.all(old.map(entry => entry.client.stop().catch(() => {})));
    if (this.disposed) return;
    for (const document of this.vscode.workspace.textDocuments || [])
      if (this.isMeoDocument(document)) this.ensureClient(document);
  }

  dispose() {
    if (this.disposed) return;
    this.disposed = true;
    for (const entry of this.clients.values())
      entry.client.stop().catch(() => {});
    this.clients.clear();
    this.failed.clear();
    this.lastVersions.clear();
    if (this.collection.dispose) this.collection.dispose();
  }
}


function registerLsp(context, vscode, channel) {
  if (!vscode || !vscode.languages || !vscode.workspace ||
      typeof vscode.languages.createDiagnosticCollection !== "function" ||
      typeof vscode.languages.registerDefinitionProvider !== "function" ||
      typeof vscode.languages.registerHoverProvider !== "function" ||
      typeof vscode.workspace.onDidOpenTextDocument !== "function" ||
      typeof vscode.workspace.onDidChangeTextDocument !== "function" ||
      typeof vscode.workspace.onDidCloseTextDocument !== "function" ||
      typeof vscode.workspace.onDidSaveTextDocument !== "function")
    return undefined;
  const collection = vscode.languages.createDiagnosticCollection("meo");
  if (!collection) return undefined;
  const manager = new LspManager(vscode, channel, collection);
  const subscriptions = context && context.subscriptions ? context.subscriptions : [];
  subscriptions.push(collection);
  const register = (method, provider) => {
    const disposable = vscode.languages[method]({ language: "meo" }, provider);
    if (disposable) subscriptions.push(disposable);
  };
  register("registerDefinitionProvider",
    makeDefinitionProvider(vscode, (document, method, params) =>
      manager.requestForDocument(document, method, params)));
  register("registerHoverProvider",
    makeHoverProvider(vscode, (document, method, params) =>
      manager.requestForDocument(document, method, params)));
  const listeners = [
    vscode.workspace.onDidOpenTextDocument(document => manager.open(document)),
    vscode.workspace.onDidChangeTextDocument(event => manager.change(event.document)),
    vscode.workspace.onDidCloseTextDocument(document => manager.close(document)),
    vscode.workspace.onDidSaveTextDocument(document => manager.save(document)),
  ];
  if (typeof vscode.workspace.onDidChangeConfiguration === "function") {
    listeners.push(vscode.workspace.onDidChangeConfiguration(event => {
      if (event && typeof event.affectsConfiguration === "function" &&
          event.affectsConfiguration("meo.compilerPath"))
        manager.restartAll();
    }));
  }
  for (const listener of listeners) if (listener) subscriptions.push(listener);
  subscriptions.push({ dispose() { manager.dispose(); } });
  for (const document of vscode.workspace.textDocuments || [])
    if (manager.isMeoDocument(document)) manager.open(document);
  return manager;
}


module.exports = { registerLsp, LspManager, LspClient };
