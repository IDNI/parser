// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Reads the setting tgf.extraGrammars. It imports no vscode module, so a
// node test loads it.

import * as os from "os";
import * as path from "path";

export interface ExtraGrammar {
  language: string;
  extensions: string[];
  grammar: string;
  // the grammar options in the order they are set, as the tgf tool gets them
  options: [string, string][];
}

export interface ExtraGrammars {
  entries: ExtraGrammar[];
  errors: string[];
}

function isStringArray(v: unknown): v is string[] {
  return Array.isArray(v) && v.every((x) => typeof x === "string");
}

// The absolute path of @p p: `~/` is the home folder and `${workspaceFolder}`
// or a relative path starts at @p workspace. Null when no folder is open.
export function resolveGrammarPath(p: string,
  workspace: string | undefined): string | null
{
  if (p.startsWith("~/")) return path.join(os.homedir(), p.slice(2));
  if (p.includes("${workspaceFolder}")) {
    if (!workspace) return null;
    return path.normalize(p.split("${workspaceFolder}").join(workspace));
  }
  if (path.isAbsolute(p)) return p;
  return workspace ? path.join(workspace, p) : null;
}

// The entries of @p value that are complete, and a message for each other.
export function parseExtraGrammars(value: unknown,
  workspace: string | undefined): ExtraGrammars
{
  const out: ExtraGrammars = { entries: [], errors: [] };
  if (value === undefined || value === null) return out;
  if (!Array.isArray(value)) {
    out.errors.push("tgf.extraGrammars is not a list");
    return out;
  }
  value.forEach((e: any, i: number) => {
    const at = `tgf.extraGrammars[${i}]`;
    if (typeof e !== "object" || e === null) {
      out.errors.push(`${at} is not an object`);
      return;
    }
    if (typeof e.language !== "string" || !e.language) {
      out.errors.push(`${at}.language is not a name`);
      return;
    }
    if (!isStringArray(e.extensions) || e.extensions.length === 0
      || e.extensions.some((x: string) => !x.startsWith(".")))
    {
      out.errors.push(`${at}.extensions is not a list of ".ext" names`);
      return;
    }
    if (typeof e.grammar !== "string" || !e.grammar) {
      out.errors.push(`${at}.grammar is not a path`);
      return;
    }
    const grammar = resolveGrammarPath(e.grammar, workspace);
    if (!grammar) {
      out.errors.push(`${at}.grammar is relative, but no folder is open`);
      return;
    }
    const options: [string, string][] = [];
    if (e.start !== undefined) {
      if (typeof e.start !== "string") {
        out.errors.push(`${at}.start is not a name`);
        return;
      }
      options.push(["start", e.start]);
    }
    if (e.dynamic !== undefined) {
      if (!isStringArray(e.dynamic)) {
        out.errors.push(`${at}.dynamic is not a list of name=value`);
        return;
      }
      options.push(["dynamic", e.dynamic.join(",")]);
    }
    if (e.options !== undefined) {
      if (typeof e.options !== "object" || e.options === null
        || Object.values(e.options).some((v) => typeof v !== "string"))
      {
        out.errors.push(`${at}.options is not an object of texts`);
        return;
      }
      for (const [k, v] of Object.entries(e.options as Record<string, string>))
        options.push([k, v]);
    }
    out.entries.push({ language: e.language, extensions: e.extensions,
      grammar, options });
  });
  return out;
}

// The calls of a highlighter of the wasm module that a compile needs.
export interface Highlighter {
  good(): boolean;
  diagnostics(): string;
  // "" when the option is set, else the printed report
  set_option(name: string, text: string): string;
  delete(): void;
}

export type Compiled<H> = { hl: H } | { error: string };

// Reads and compiles the grammar of @p entry and sets its options. A failed
// step deletes the highlighter and gives the reason.
export function compileExtraGrammar<H extends Highlighter>(
  HL: { syntax_highlighting: new (src: string) => H },
  entry: ExtraGrammar, read: (file: string) => string): Compiled<H>
{
  let src: string;
  try {
    src = read(entry.grammar);
  } catch (e) {
    return { error: `cannot read the grammar: ${e}` };
  }
  let hl: H;
  try {
    hl = new HL.syntax_highlighting(src);
  } catch (e) {
    return { error: `EXCEPTION compiling: ${e}` };
  }
  if (!hl.good()) {
    const why = hl.diagnostics();
    hl.delete();
    return { error: `FAILED to compile - ${why}` };
  }
  for (const [name, text] of entry.options) {
    const why = hl.set_option(name, text);
    if (why) {
      hl.delete();
      return { error: `option ${name} ${text}: ${why}` };
    }
  }
  return { hl };
}

// The entry whose extension ends @p file, the longest one first, so
// `.tgf.test` wins over `.test`.
export function entryForFile<E extends { extensions: string[] }>(
  entries: E[], file: string): E | undefined
{
  let best: E | undefined;
  let len = 0;
  for (const e of entries)
    for (const ext of e.extensions)
      if (file.endsWith(ext) && ext.length > len) {
        best = e;
        len = ext.length;
      }
  return best;
}
