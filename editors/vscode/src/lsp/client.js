"use strict";

const fs = require("fs");
const path = require("path");
const { JsonRpcConnection } = require("./rpc");
const {
  getCompilerPath,
  getProjectCommand,
  resolveCompilerPath,
  findProjectRoot,
} = require("../project");
const { reportFailure } = require("../feedback");
const {
  makePresentationProvider, tokenTypes,
  makeCompletionProvider, makeSignatureProvider, makeRenameProvider,
  makeDefinitionProvider,
  makeReferenceProvider, makeHighlightProvider, toLocation,
  makeSymbolProvider,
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
    this.revision = 0;
    this.documents = new Map();
    this.watchers = new Map();
    this.initialized = false;
    this.connection = null;
  }

  async start() {
    const meow = require("../meow");
    const project = meow.isMeow(this.root) ? await meow.describe(this.command, this.root) : null;
    const rootUri = this.vscode.Uri.file(project ? project.backendRoot : this.root).toString();
    this.backendRoot = project?.backendRoot;
    this.connection = new JsonRpcConnection({
      command: this.command,
      args: ["lsp", "--stdio"],
      cwd: this.root,
      onNotification: (method, params) => {
        if (method === "window/logMessage" && params && params.message) {
          this.channel.appendLine(this.root + ": " + params.message);
          if (params.type === 2) this.vscode.window.setStatusBarMessage(params.message, 6000);
        }
        if (method === "meo/dependencyRoots" && this.initialized && Array.isArray(params))
          this.watchProject(params);
        if (method === "textDocument/publishDiagnostics" && this.handlers.onDiagnostics)
          this.handlers.onDiagnostics(params);
      },
      onExit: this.handlers.onExit,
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
        initializationOptions: { dependencyRoots: "watch" },
        workspaceFolders: [{ uri: rootUri, name: path.basename(this.root) }],
      }, 15000);
      if (!this.connection) return;
      this.initialized = true;
      this.connection.notify("initialized", {});
      this.watchProject();
    } catch (error) {
      try { await this.connection.close(500); } catch (_ignored) {}
      throw error;
    }
  }

  watchProject(dependencies = []) {
    const roots = new Set([this.root, ...(this.backendRoot ? [this.backendRoot] : []), ...dependencies.filter(root =>
      typeof root === "string" && path.isAbsolute(root))]);
    for (const [root, watcher] of this.watchers) {
      if (!roots.has(root)) {
        watcher.dispose();
        this.watchers.delete(root);
      }
    }
    for (const root of roots)
      if (!this.watchers.has(root)) this.watchRoot(root);
  }

  watchRoot(root) {
    const { workspace, RelativePattern } = this.vscode;
    if (!workspace.createFileSystemWatcher || !RelativePattern) return;
    const pattern = new RelativePattern(root, "**/{*.meo,meo.toml,meo.lock,meo.sources.lock,package-transaction.toml,meow.toml,meow.lock}");
    const watcher = workspace.createFileSystemWatcher(pattern);
    this.watchers.set(root, watcher);
    const changed = async (uri, type) => {
      if (!this.initialized) return;
      if (uri.fsPath && (["meow.toml", "meow.lock"].includes(path.basename(uri.fsPath)) ||
          (this.backendRoot && path.basename(uri.fsPath) === "meo.sources.lock" && !path.relative(this.root, path.dirname(uri.fsPath))))) {
        try { await require("../meow").describe(this.command, this.root); }
        catch (error) { this.channel.appendLine(error.message); return; }
        if (!this.initialized) return;
      }
      const key = uri.toString();
      const open = workspace.textDocuments.find(doc => doc.uri.toString() === key);
      if (type === 3 && open && open.isDirty) return;
      if (type === 3) this.documents.delete(key);
      if (root === this.root && type === 1 && open && open.languageId === "meo") this.openDocument(open);
      this.revision++;
      this.connection.notify("workspace/didChangeWatchedFiles", {
        changes: [{ uri: key, type }],
      });
    };
    watcher.onDidCreate(uri => changed(uri, 1));
    watcher.onDidChange(uri => changed(uri, 2));
    watcher.onDidDelete(uri => changed(uri, 3));
  }

  openDocument(document) {
    if (!this.initialized || !document || !document.uri) return;
    const uri = document.uri.toString();
    if (this.documents.has(uri)) return;
    this.revision++;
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
    this.revision++;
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
    this.revision++;
    this.connection.notify("textDocument/didSave", {
      textDocument: { uri }, text: document.getText(),
    });
  }

  closeDocument(document) {
    if (!this.initialized || !document || !document.uri) return;
    const uri = document.uri.toString();
    if (!this.documents.delete(uri)) return;
    this.revision++;
    this.connection.notify("textDocument/didClose", { textDocument: { uri } });
  }

  request(method, params, token) {
    if (!this.connection) return Promise.reject(new Error("language server is not started"));
    return this.connection.request(method, params, 0, token);
  }

  async stop() {
    for (const watcher of this.watchers.values()) watcher.dispose();
    this.watchers.clear();
    if (!this.connection) return;
    const connection = this.connection;
    this.connection = null;
    this.initialized = false;
    this.documents.clear();
    try {
      await connection.request("shutdown", null, 700);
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
    this.folderRevision = 0;
    this.failed = new Map();
    this.lastVersions = new Map();
    this.disposed = false;
    this.closedTabs = new WeakSet();
    this.retried = new Set();
    this.stopping = new Set();
    this.status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left);
    this.status.command = "meo.showLspLog";
    this.updateStatus();
    this.status.show();
  }

  updateStatus() {
    if (this.disposed) return;
    const ready = [...this.clients.values()].filter(e => e.client.initialized).length;
    this.status.text = "Meo LSP: " + ready + " ready" +
      (this.clients.size > ready ? ", starting" : "") +
      (this.failed.size ? ", " + this.failed.size + " failed" : "");
    this.status.tooltip = [...this.clients.keys(), ...this.failed.keys()].join("\n");
  }

  retire(key) {
    const entry = this.clients.get(key);
    if (!entry) return Promise.resolve();
    this.clients.delete(key);
    for (const uri of entry.client.documents.keys()) {
      this.lastVersions.delete(uri);
      this.collection.delete(this.vscode.Uri.parse(uri));
    }
    this.updateStatus();
    const stopped = entry.client.stop().catch(error => this.channel.appendLine(error.message));
    this.stopping.add(stopped);
    stopped.finally(() => this.stopping.delete(stopped));
    return stopped;
  }

  documents(root) {
    return this.vscode.workspace.textDocuments.filter(doc =>
      !doc.isClosed && this.isMeoDocument(doc) && this.sameRoot(doc, root));
  }

  async restart(root, automatic = false) {
    const key = this.key(root);
    if (!automatic) this.retried.delete(key);
    this.failed.delete(key);
    await this.retire(key);
    this.updateStatus();
    const [doc] = this.documents(root);
    if (doc && !this.disposed) return Boolean(await this.ensureClient(doc));
    return false;
  }

  serverExited(key, client, code, signal) {
    if (this.disposed || this.clients.get(key)?.client !== client || !client.initialized) return;
    this.channel.appendLine("Server exited for " + key + " (" + (signal || code) + ")");
    if (this.retried.has(key)) {
      this.retire(key);
      this.failOnce(key, "Meo language server stopped again. Restart Language Server to retry.",
        ["Show Output"]);
      return;
    }
    this.retried.add(key);
    this.restart(client.root, true);
  }

  isMeoDocument(document) {
    if (this.closedTabs.has(document) || !document || !document.uri || typeof document.uri.fsPath !== "string")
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
    this.updateStatus();
    reportFailure(this.vscode, this.channel, message, actions);
  }

  async ensureClient(document) {
    if (this.disposed || document.isClosed || this.closedTabs.has(document)) return undefined;
    const root = this.rootForDocument(document);
    if (!root) return undefined;
    return this.ensureRoot(root);
  }

  foldersChanged(removed) {
    ++this.folderRevision;
    for (const folder of removed) {
      for (const key of new Set([...this.clients.keys(), ...this.failed.keys(), ...this.retried])) {
        const relative = path.relative(this.key(folder.uri.fsPath), key);
        if (path.isAbsolute(relative) || relative === ".." || relative.startsWith(".." + path.sep))
          continue;
        this.failed.delete(key);
        this.retried.delete(key);
        this.retire(key);
      }
    }
    this.updateStatus();
  }

  async workspaceSymbols(query, token) {
    const revision = this.folderRevision;
    const roots = new Map([...this.clients].map(([key, entry]) => [key, entry.root]));
    for (const folder of this.vscode.workspace.workspaceFolders || []) {
      const root = folder.uri.fsPath;
      if (folder.uri.scheme === "file" && fs.existsSync(path.join(root, "meo.toml")))
        roots.set(this.key(root), root);
    }
    const results = [];
    for (const [key, root] of roots) {
      if (token.isCancellationRequested || this.disposed || revision !== this.folderRevision) return [];
      const entry = await this.ensureRoot(root);
      if (!entry || token.isCancellationRequested) continue;
      try {
        const items = await entry.client.request("workspace/symbol", { query }, token);
        if (Array.isArray(items)) results.push({ key, entry, items });
      } catch (error) {
        if (!token.isCancellationRequested) this.channel.appendLine(root + ": " + error.message);
      }
    }
    if (token.isCancellationRequested || revision !== this.folderRevision) return [];
    return results.filter(({ key, entry }) => this.clients.get(key) === entry)
      .flatMap(({ items }) => items.map(item => new this.vscode.SymbolInformation(
        item.name, item.kind - 1, item.containerName || "", toLocation(this.vscode, item.location))));
  }

  async ensureRoot(root) {
    const key = this.key(root);
    const existing = this.clients.get(key);
    if (existing) return existing.ready;
    if (this.failed.has(key)) return undefined;
    const configured = getProjectCommand(this.vscode, root);
    const compiler = resolveCompilerPath(configured, root);
    if (!compiler) {
      this.failOnce(key,
        `Meo: cannot find compiler '${configured}'. Install it or set meo.compilerPath.`,
        ["Open Settings", "Show Output"]);
      return undefined;
    }
    const client = new LspClient(this.vscode, root, compiler, this.channel, {
      onExit: (code, signal) => this.serverExited(key, client, code, signal),
      onDiagnostics: params => {
        if (this.clients.get(key)?.client === client) this.handleDiagnostics(params);
      },
      onError: error => this.channel.appendLine(
        "Meo language server: " + (error && error.message ? error.message : String(error))),
    });
    const entry = { client, root, ready: null };
    this.clients.set(key, entry);
    this.updateStatus();
    entry.ready = (async () => {
      try {
        await client.start();
      } catch (error) {
        if (this.clients.get(key) !== entry) {
          await client.stop();
          return undefined;
        }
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
      if (this.disposed || this.clients.get(key) !== entry) {
        try { await client.stop(); } catch (_ignored) {}
        return undefined;
      }
      for (const open of this.vscode.workspace.textDocuments || [])
        if (this.isMeoDocument(open) && this.sameRoot(open, root))
          client.openDocument(open);
      this.channel.appendLine("Language server ready for " + root);
      this.updateStatus();
      return entry;
    })();
    return entry.ready;
  }

  async requestForDocument(document, method, params, token) {
    const version = document.version;
    const entry = await this.ensureClient(document);
    const current = () => entry && !this.disposed && !document.isClosed &&
      this.clients.get(this.key(entry.root)) === entry && document.version === version &&
      !token?.isCancellationRequested;
    if (!current()) return undefined;
    entry.client.openDocument(document);
    try {
      const revision = entry.client.revision;
      const result = await entry.client.request(method, {
        textDocument: { uri: document.uri.toString(), version: document.version },
        ...params,
      }, token);
      return current() && entry.client.revision === revision ? result : undefined;
    } catch (error) {
      if (!current() || error.code === -32800) return undefined;
      if (method === "textDocument/rename" || method === "textDocument/prepareRename") throw error;
      if (error.code === -32801) return undefined;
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
    if (!open || (version !== undefined && version !== open.version)) return;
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
      if (entry && this.isMeoDocument(document) && !document.isClosed) entry.client.openDocument(document);
    });
  }

  change(document) {
    if (!this.isMeoDocument(document)) return;
    this.ensureClient(document).then(entry => {
      if (entry && this.isMeoDocument(document) && !document.isClosed) entry.client.changeDocument(document);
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

  // VS Code can keep a clean TextDocument alive long after its last tab closes.
  tabsChanged(event) {
    const uris = tab => [tab.input?.uri, tab.input?.original, tab.input?.modified]
      .filter(Boolean).map(uri => uri.toString());
    const visible = new Set(this.vscode.window.tabGroups.all.flatMap(group =>
      group.tabs.flatMap(uris)));
    const closed = new Set(event.closed.flatMap(uris));
    for (const doc of this.vscode.workspace.textDocuments) {
      const uri = doc.uri.toString();
      if (visible.has(uri)) {
        if (this.closedTabs.delete(doc)) this.open(doc);
      } else if (closed.has(uri) && !doc.isDirty && this.isMeoDocument(doc)) {
        this.closedTabs.add(doc);
        this.close(doc);
      }
    }
  }

  close(document) {
    if (!this.closedTabs.has(document) && !this.isMeoDocument(document)) return;
    const root = this.rootForDocument(document);
    if (root) {
      const entry = this.clients.get(this.key(root));
      if (!this.documents(root).some(doc => doc !== document)) {
        const key = this.key(root);
        this.failed.delete(key);
        this.retried.delete(key);
        this.retire(key);
        this.updateStatus();
      } else if (entry) {
        entry.client.closeDocument(document);
      }
    }
    const uri = document.uri.toString();
    this.lastVersions.delete(uri);
    if (this.collection.delete) this.collection.delete(document.uri);
    else this.collection.set(document.uri, []);
  }

  async restartAll() {
    if (this.disposed) return;
    this.failed.clear();
    this.retried.clear();
    this.lastVersions.clear();
    this.collection.clear();
    await Promise.all([...this.clients.keys()].map(key => this.retire(key)));
    this.updateStatus();
    if (this.disposed) return;
    for (const document of this.vscode.workspace.textDocuments || [])
      if (this.isMeoDocument(document)) this.ensureClient(document);
  }

  dispose() {
    if (this.disposed) return this.done;
    this.disposed = true;
    for (const key of this.clients.keys()) this.retire(key);
    this.done = Promise.all([...this.stopping]);
    this.status.dispose();
    this.retried.clear();
    this.failed.clear();
    this.lastVersions.clear();
    this.collection.dispose();
    return this.done;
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
  const log = vscode.window.createOutputChannel("Meo Language Server");
  const manager = new LspManager(vscode, log, collection);
  const subscriptions = context && context.subscriptions ? context.subscriptions : [];
  subscriptions.push(log,
    vscode.commands.registerCommand("meo.showLspLog", () => log.show(true)),
    vscode.commands.registerCommand("meo.restartLsp", () => {
      const doc = vscode.window.activeTextEditor?.document;
      const root = doc && manager.rootForDocument(doc);
      if (root) return manager.restart(root);
      vscode.window.showInformationMessage("Open a Meo file to restart its language server.");
      return false;
    }));
  const register = (method, provider) => {
    const disposable = vscode.languages[method]({ language: "meo" }, provider);
    if (disposable) subscriptions.push(disposable);
  };
  const request = (...args) => manager.requestForDocument(...args);
  subscriptions.push(vscode.languages.registerCompletionItemProvider(
    { language: "meo" }, makeCompletionProvider(vscode, request), "."));
  subscriptions.push(vscode.languages.registerSignatureHelpProvider(
    { language: "meo" }, makeSignatureProvider(vscode, request), "(", ",", "="));
  const presentation = makePresentationProvider(vscode, request);
  if (vscode.languages.registerDocumentSemanticTokensProvider)
    subscriptions.push(vscode.languages.registerDocumentSemanticTokensProvider(
      { language: "meo" }, presentation, new vscode.SemanticTokensLegend(tokenTypes, ["declaration"])));
  for (const method of ["registerInlayHintsProvider", "registerDocumentFormattingEditProvider",
    "registerCodeActionsProvider"]) {
    if (vscode.languages[method]) register(method, presentation);
  }
  register("registerRenameProvider", makeRenameProvider(vscode, request));
  register("registerReferenceProvider", makeReferenceProvider(vscode, request));
  register("registerDocumentHighlightProvider", makeHighlightProvider(vscode, request));
  subscriptions.push(vscode.languages.registerWorkspaceSymbolProvider({
    provideWorkspaceSymbols: (query, token) => manager.workspaceSymbols(query, token),
  }));
  register("registerDocumentSymbolProvider",
    makeSymbolProvider(vscode, (...args) => manager.requestForDocument(...args)));
  register("registerDefinitionProvider",
    makeDefinitionProvider(vscode, (document, method, params, token) =>
      manager.requestForDocument(document, method, params, token)));
  register("registerHoverProvider",
    makeHoverProvider(vscode, (document, method, params, token) =>
      manager.requestForDocument(document, method, params, token)));
  const listeners = [
    vscode.workspace.onDidOpenTextDocument(document => manager.open(document)),
    vscode.workspace.onDidChangeTextDocument(event => manager.change(event.document)),
    vscode.workspace.onDidCloseTextDocument(document => manager.close(document)),
    vscode.workspace.onDidSaveTextDocument(document => manager.save(document)),
  ];
  listeners.push(vscode.workspace.onDidChangeWorkspaceFolders(event =>
    manager.foldersChanged(event.removed)));
  if (vscode.window.tabGroups)
    listeners.push(vscode.window.tabGroups.onDidChangeTabs(event => manager.tabsChanged(event)));
  if (typeof vscode.workspace.onDidChangeConfiguration === "function") {
    listeners.push(vscode.workspace.onDidChangeConfiguration(event => {
      if (event && typeof event.affectsConfiguration === "function" &&
          (event.affectsConfiguration("meo.compilerPath") || event.affectsConfiguration("meow.executablePath")))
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
