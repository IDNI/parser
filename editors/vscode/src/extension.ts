import * as vscode from "vscode";
import * as path from "path";
import * as fs from "fs";
import { ExtraGrammar, compileExtraGrammar, entryForFile, parseExtraGrammars }
  from "./extra_grammars";

// ---------------------------------------------------------------------------
// WASM module types
// ---------------------------------------------------------------------------

interface TGFSyntaxHighlightingModule {
  syntax_highlighting: { new (grammarSource: string): TGFSyntaxHighlighting };
  get_token_types(): { size(): number; get(i: number): string };
  get_token_modifiers(): { size(): number; get(i: number): string };
}

interface TGFSyntaxHighlighting {
  good(): boolean;
  diagnostics(): string;
  // the next get_tokens() replaces it, so read it right after the call
  text_diagnostics(): string;
  get_tokens(source: string): { size(): number; get(i: number): number; delete(): void };
  get_nt_name(id: number): string;
  get_nt_type(id: number): string;
  nt_count(): number;
  // "" when the option is set, else the printed report
  set_option(name: string, text: string): string;
  delete(): void;
}

// ---------------------------------------------------------------------------
// Grammar cache
// ---------------------------------------------------------------------------

interface CachedGrammar {
  hl: TGFSyntaxHighlighting;
  tokenTypes: string[];
  tokenModifiers: string[];
}

interface GrammarEntry {
  path: string;
  also?: string[];
}

type GrammarsConfig = Record<string, GrammarEntry>;

const grammarCache = new Map<string, CachedGrammar>();
// Each entry of tgf.extraGrammars. cached is null until its grammar compiles.
interface ExtraState {
  entry: ExtraGrammar;
  cached: CachedGrammar | null;
  changed: vscode.EventEmitter<void>;
}
let extraGrammars: ExtraState[] = [];
let extraDisposables: vscode.Disposable[] = [];
// the wait after a file event, so one save loads the grammar once
const reloadDelayMs = 100;
let statusBar: vscode.StatusBarItem;
let output: vscode.OutputChannel;
let textWarnings: vscode.DiagnosticCollection;

// ---------------------------------------------------------------------------
// Activation
// ---------------------------------------------------------------------------

export async function activate(context: vscode.ExtensionContext) {
  output = vscode.window.createOutputChannel("TGF");
  context.subscriptions.push(output);
  output.appendLine("=== activate ===");

  textWarnings = vscode.languages.createDiagnosticCollection("tgf");
  context.subscriptions.push(textWarnings,
    vscode.workspace.onDidCloseTextDocument(
      (doc) => textWarnings.delete(doc.uri)));

  statusBar = vscode.window.createStatusBarItem(
    vscode.StatusBarAlignment.Left, 1000);
  statusBar.name = "TGF";
  statusBar.text = "$(sync~spin) TGF: loading...";
  statusBar.show();
  context.subscriptions.push(statusBar);

  try {
    await doActivate(context);
  } catch (e) {
    output.appendLine("FATAL: " + e);
    statusBar.text = "$(error) TGF: activation failed";
    statusBar.tooltip = String(e);
    vscode.window.showErrorMessage("TGF activation failed: " + e);
  }
}

async function doActivate(context: vscode.ExtensionContext) {
  // Load WASM (bust require cache safely).
  const wasmPath = path.join(context.extensionPath, "wasm", "syntax_highlighting.js");
  output.appendLine("wasm path: " + wasmPath);
  try { delete require.cache[require.resolve(wasmPath)]; } catch (_) {}
  output.appendLine("requiring wasm...");
  const factory = require(wasmPath);
  output.appendLine("wasm required, awaiting factory...");
  const HL: TGFSyntaxHighlightingModule = await factory();
  output.appendLine("wasm factory returned");

  // Build legend.
  const rawTypes = HL.get_token_types();
  const rawMods = HL.get_token_modifiers();
  const tokenTypes: string[] = [];
  const tokenModifiers: string[] = [];
  for (let i = 0; i < rawTypes.size(); i++) tokenTypes.push(rawTypes.get(i));
  for (let i = 0; i < rawMods.size(); i++) tokenModifiers.push(rawMods.get(i));
  output.appendLine("legend: " + tokenTypes.join(", "));

  const legend = new vscode.SemanticTokensLegend(tokenTypes, tokenModifiers);

  // grammars.json lists the language ids and their "also" aliases.
  const grammarsJsonPath = path.join(context.extensionPath, "grammars.json");
  let grammarsConfig: GrammarsConfig = {};
  try {
    grammarsConfig = JSON.parse(fs.readFileSync(grammarsJsonPath, "utf8"));
  } catch (e) {
    output.appendLine(`FATAL: could not read/parse grammars.json at ${grammarsJsonPath}: ${e}`);
    vscode.window.showErrorMessage(
      `TGF: could not read grammars.json: ${e}`);
  }

  let loaded = 0;
  for (const [langId, entry] of Object.entries(grammarsConfig)) {
    const grammarPath = path.join(context.extensionPath, "grammars", `${langId}.tgf`);
    let src: string;
    try {
      src = fs.readFileSync(grammarPath, "utf8");
    } catch (e) {
      output.appendLine(`${langId}: could not read grammar file ${grammarPath}: ${e}`);
      continue;
    }
    let hl: TGFSyntaxHighlighting;
    try {
      output.appendLine(`compiling ${langId} from ${grammarPath} (${src.length} bytes)...`);
      hl = new HL.syntax_highlighting(src);
    } catch (e) {
      output.appendLine(`${langId}: EXCEPTION compiling ${grammarPath}: ${e}`);
      continue;
    }
    if (!hl.good()) {
      output.appendLine(`${langId}: FAILED to compile ${grammarPath} - ${hl.diagnostics()}`);
      vscode.window.showErrorMessage(
        `TGF: failed to compile grammar for ${langId}. See output panel.`);
      hl.delete();
      continue;
    }

    const cached: CachedGrammar = { hl, tokenTypes, tokenModifiers };
    grammarCache.set(langId, cached);
    context.subscriptions.push(
      vscode.languages.registerDocumentSemanticTokensProvider(
        { language: langId },
        new TGFTokenProvider(cached, legend, output),
        legend
      )
    );
    output.appendLine(`${langId}: OK, provider registered`);
    loaded++;

    for (const alsoId of entry.also ?? []) {
      grammarCache.set(alsoId, cached);
      context.subscriptions.push(
        vscode.languages.registerDocumentSemanticTokensProvider(
          { language: alsoId },
          new TGFTokenProvider(cached, legend, output),
          legend
        )
      );
      output.appendLine(`${langId}: also registered for ${alsoId}`);
    }
  }

  const showStatus = () => {
    const all = loaded + loadedExtraGrammars().length;
    statusBar.text = all > 0
      ? `$(check) TGF: ${all} grammar(s)`
      : `$(error) TGF: no grammars loaded`;
  };
  loadExtraGrammars(HL, tokenTypes, tokenModifiers, legend, showStatus);
  showStatus();
  output.appendLine(`activated, ${loaded} grammars loaded, `
    + `${loadedExtraGrammars().length} from tgf.extraGrammars`);
  context.subscriptions.push(
    vscode.workspace.onDidChangeConfiguration((ev) => {
      if (!ev.affectsConfiguration("tgf.extraGrammars")) return;
      output.appendLine("tgf.extraGrammars changed, loading again");
      loadExtraGrammars(HL, tokenTypes, tokenModifiers, legend, showStatus);
      showStatus();
    }),
    { dispose: disposeExtraGrammars });

  // Debug command: show all tokens for current document.
  context.subscriptions.push(
    vscode.commands.registerCommand("tgf.showTokens", async () => {
      const editor = vscode.window.activeTextEditor;
      if (!editor) return;
      const cached = grammarFor(editor.document);
      if (!cached) {
        vscode.window.showInformationMessage("No grammar loaded");
        return;
      }
      const text = editor.document.getText();
      const raw = cached.hl.get_tokens(text);
      showTextWarning(editor.document, cached.hl);
      const count = raw.size();
      output.show();
      output.appendLine(`=== all tokens (${count / 5}) ===`);
      let line = 0, col = 0;
      for (let i = 0; i < count; i += 5) {
        const dl = raw.get(i), dc = raw.get(i + 1);
        const len = raw.get(i + 2), ty = raw.get(i + 3);
        if (dl === 0) col += dc; else { line += dl; col = dc; }
        const tname = ty < cached.tokenTypes.length
          ? cached.tokenTypes[ty] : "?";
        const t = text.substring(
          offsetForLineCol(text, line, col),
          offsetForLineCol(text, line, col) + len);
        output.appendLine(`  L${line+1}:${col+1} [${tname}] ${JSON.stringify(t)}`);
      }
      raw.delete();
    })
  );
  context.subscriptions.push(
    vscode.commands.registerCommand("tgf.inspectTokens", async () => {
      const editor = vscode.window.activeTextEditor;
      if (!editor) return;
      const langId = editor.document.languageId;
      const cached = grammarFor(editor.document);
      if (!cached) {
        vscode.window.showInformationMessage(`No grammar loaded for ${langId}`);
        return;
      }
      const text = editor.document.getText();
      const raw = cached.hl.get_tokens(text);
      showTextWarning(editor.document, cached.hl);
      const count = raw.size();
      // Find tokens covering the cursor.
      const pos = editor.selection.active;
      const offset = editor.document.offsetAt(pos);
      let line = 0, col = 0, byteOffset = 0;
      const matches: string[] = [];
      for (let i = 0; i < count; i += 5) {
        const dl = raw.get(i), dc = raw.get(i + 1);
        const len = raw.get(i + 2), ty = raw.get(i + 3);
        if (dl === 0) col += dc; else { line += dl; col = dc; }
        // Compute byte offset for this token.
        const tokenOffset = offsetForLineCol(text, line, col);
        if (tokenOffset <= offset && offset < tokenOffset + len) {
          const tname = ty < cached.tokenTypes.length
            ? cached.tokenTypes[ty] : "?";
          const tokenText = text.substring(tokenOffset, tokenOffset + len);
          matches.push(`[${tname}] "${tokenText}" @ L${line+1}:${col+1}`);
        }
      }
      raw.delete();
      if (matches.length > 0) {
        output.appendLine("inspect: " + matches.join("; "));
        vscode.window.showInformationMessage(
          `Tokens at cursor: ${matches.join(", ")}`);
      } else {
        vscode.window.showInformationMessage(
          `No token at cursor (L${pos.line+1}:${pos.character+1})`);
      }
    })
  );

  // Debug command: show classification map for loaded languages.
  context.subscriptions.push(
    vscode.commands.registerCommand("tgf.showMap", async () => {
      output.show();
      const seen = new Set<object>();
      const all: [string, CachedGrammar][] = [...grammarCache,
        ...loadedExtraGrammars().map((x): [string, CachedGrammar] =>
          [x.entry.language, x.cached])];
      for (const [langId, cached] of all) {
        if (seen.has(cached)) continue;
        seen.add(cached);
        output.appendLine(`=== ${langId} ===`);
        let printed = 0;
        const ntCount = cached.hl.nt_count();
        for (let i = 0; i < ntCount && printed < 200; i++) {
          const name = cached.hl.get_nt_name(i);
          if (!name) continue;
          // Skip internal/transparent nonterminals.
          if (name.startsWith("__E_") || name.startsWith("__B_")
            || name.startsWith("__N_") || name === "_"
            || name === "__" || name === "ws")
            continue;
          const type = cached.hl.get_nt_type(i);
          output.appendLine(`  nt[${i}] "${name}" -> ${type}`);
          printed++;
        }
        output.appendLine(`  (${printed} nonterminals)`);
      }
    })
  );
}

// The grammar of the language of @p doc, else of the file extension.
function grammarFor(doc: vscode.TextDocument): CachedGrammar | undefined {
  const extra = loadedExtraGrammars();
  const byLanguage = grammarCache.get(doc.languageId)
    ?? extra.find((x) => x.entry.language === doc.languageId)?.cached;
  if (byLanguage) return byLanguage;
  return entryForFile(extra.map((x) => ({
    extensions: x.entry.extensions, cached: x.cached })),
    doc.uri.path)?.cached;
}

function loadedExtraGrammars() {
  return extraGrammars.filter(
    (x): x is ExtraState & { cached: CachedGrammar } => x.cached !== null);
}

function disposeExtraGrammars() {
  for (const d of extraDisposables) d.dispose();
  extraDisposables = [];
  for (const x of extraGrammars) x.cached?.hl.delete();
  extraGrammars = [];
}

// Compiles each grammar of tgf.extraGrammars and watches its file. A
// language that no extension declares has no id in VS Code, so a file
// pattern selects its files.
function loadExtraGrammars(HL: TGFSyntaxHighlightingModule,
  tokenTypes: string[], tokenModifiers: string[],
  legend: vscode.SemanticTokensLegend, showStatus: () => void)
{
  disposeExtraGrammars();
  const workspace = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
  const parsed = parseExtraGrammars(
    vscode.workspace.getConfiguration("tgf").get("extraGrammars"), workspace);
  const failures = [...parsed.errors];
  const read = (file: string) => fs.readFileSync(file, "utf8");
  const where = (x: ExtraState) => `${x.entry.language} (${x.entry.grammar})`;

  const register = (x: ExtraState, cached: CachedGrammar) => {
    x.cached = cached;
    const selector: vscode.DocumentFilter[] = [
      { language: x.entry.language },
      ...x.entry.extensions.map((ext) => ({ pattern: `**/*${ext}` })),
    ];
    extraDisposables.push(
      vscode.languages.registerDocumentSemanticTokensProvider(selector,
        new TGFTokenProvider(cached, legend, output, x.changed.event),
        legend));
    output.appendLine(`${where(x)}: OK, provider registered for `
      + x.entry.extensions.join(" "));
  };

  // The old grammar stays until the new one compiles with its options.
  const reload = (x: ExtraState) => {
    const c = compileExtraGrammar(HL, x.entry, read);
    if ("error" in c) {
      output.appendLine(`tgf.extraGrammars: ${where(x)}: ${c.error}`);
      vscode.window.showErrorMessage(
        `TGF: the grammar of ${x.entry.language} failed. See output panel.`);
      return;
    }
    if (!x.cached) {
      register(x, { hl: c.hl, tokenTypes, tokenModifiers });
      showStatus();
      return;
    }
    const old = x.cached.hl;
    x.cached.hl = c.hl;
    old.delete();
    output.appendLine(`${where(x)}: loaded again`);
    x.changed.fire();
  };

  const watch = (x: ExtraState) => {
			// A relative pattern also watches files outside the workspace.
    const watcher = vscode.workspace.createFileSystemWatcher(
      new vscode.RelativePattern(vscode.Uri.file(path.dirname(x.entry.grammar)),
        path.basename(x.entry.grammar)));
    let timer: ReturnType<typeof setTimeout> | undefined;
    const schedule = () => {
      if (timer) clearTimeout(timer);
      timer = setTimeout(() => { timer = undefined; reload(x); },
        reloadDelayMs);
    };
    extraDisposables.push(watcher,
      watcher.onDidChange(schedule),
      watcher.onDidCreate(schedule),
      watcher.onDidDelete(() => output.appendLine(
        `tgf.extraGrammars: ${where(x)}: the grammar file is deleted, `
        + "the loaded grammar stays")),
      { dispose: () => { if (timer) clearTimeout(timer); } });
  };

  for (const entry of parsed.entries) {
    const x: ExtraState = { entry, cached: null,
      changed: new vscode.EventEmitter<void>() };
    extraGrammars.push(x);
    extraDisposables.push(x.changed);
    watch(x);
    const c = compileExtraGrammar(HL, entry, read);
    if ("error" in c) failures.push(`${where(x)}: ${c.error}`);
    else register(x, { hl: c.hl, tokenTypes, tokenModifiers });
  }
  for (const f of failures) output.appendLine("tgf.extraGrammars: " + f);
  if (failures.length > 0)
    vscode.window.showErrorMessage(
      `TGF: ${failures.length} entry(s) of tgf.extraGrammars failed. `
      + "See output panel.");
}

function offsetForLineCol(text: string, line: number, col: number): number {
  let offset = 0;
  for (let l = 0; l < line; l++) {
    const nl = text.indexOf("\n", offset);
    if (nl < 0) return text.length;
    offset = nl + 1;
  }
  return offset + col;
}

			// The warning covers the whole text, so it sits at the first line.
function showTextWarning(
  document: vscode.TextDocument, hl: TGFSyntaxHighlighting
) {
  const warning = hl.text_diagnostics().trim();
  if (!warning) {
    textWarnings.delete(document.uri);
    return;
  }
  const d = new vscode.Diagnostic(document.lineAt(0).range, warning,
    vscode.DiagnosticSeverity.Warning);
  d.source = "tgf";
  textWarnings.set(document.uri, [d]);
}

export function deactivate() {
  disposeExtraGrammars();
  const seen = new Set<CachedGrammar>();
  for (const cached of grammarCache.values()) {
    if (seen.has(cached)) continue;
    seen.add(cached);
    cached.hl.delete();
  }
  grammarCache.clear();
}

// ---------------------------------------------------------------------------
// Token provider
// ---------------------------------------------------------------------------

class TGFTokenProvider implements vscode.DocumentSemanticTokensProvider {
  private debounceTimer: ReturnType<typeof setTimeout> | null = null;
  private pendingResolve:
    ((v: vscode.SemanticTokens | null) => void) | null = null;
  private debounceMs = 200;

  constructor(
    private cached: CachedGrammar,
    private legend: vscode.SemanticTokensLegend,
    private output: vscode.OutputChannel,
    readonly onDidChangeSemanticTokens?: vscode.Event<void>
  ) {}

  async provideDocumentSemanticTokens(
    document: vscode.TextDocument,
    token: vscode.CancellationToken
  ): Promise<vscode.SemanticTokens | null> {
    // Supersede any in-flight debounced request so it resolves to null.
    if (this.debounceTimer) {
      clearTimeout(this.debounceTimer);
      this.debounceTimer = null;
      if (this.pendingResolve) { this.pendingResolve(null); }
      this.pendingResolve = null;
    }

    return new Promise((resolve) => {
      this.pendingResolve = resolve;
      const timer = setTimeout(() => {
        if (this.debounceTimer !== timer) return;
        this.debounceTimer = null;
        this.pendingResolve = null;
        resolve(token.isCancellationRequested
          ? null : this.computeTokens(document));
      }, this.debounceMs);
      this.debounceTimer = timer;

      token.onCancellationRequested(() => {
        if (this.debounceTimer !== timer) return;
        clearTimeout(timer);
        this.debounceTimer = null;
        this.pendingResolve = null;
        resolve(null);
      });
    });
  }

  private computeTokens(
    document: vscode.TextDocument
  ): vscode.SemanticTokens | null {
    try {
      const text = document.getText();
      this.output.appendLine(
        `computeTokens: ${document.languageId} ${text.length} bytes`);
      const raw = this.cached.hl.get_tokens(text);
      showTextWarning(document, this.cached.hl);
      const count = raw.size();
      this.output.appendLine(`  -> ${count / 5} tokens`);

      if (count === 0) {
        raw.delete();
        return null;
      }

      const data = new Uint32Array(count);
      for (let i = 0; i < count; i++) data[i] = raw.get(i);
      raw.delete();

      return new vscode.SemanticTokens(data, undefined);
    } catch (e) {
      this.output.appendLine(`  ERROR: ${e}`);
      return null;
    }
  }
}
