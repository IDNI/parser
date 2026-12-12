// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Highlights a buffer with the tokens of `tgf <grammar> highlight` or of a
// specialized binary such as `json_grammar highlight`.

const editor = getEditor();

const NAMESPACE = "tgf_highlight";

// The theme key of each token type, so the color theme applies.
const THEME_KEYS: Record<string, string> = {
	keyword: "syntax.keyword",
	operator: "syntax.operator",
	string: "syntax.string",
	comment: "syntax.comment",
	number: "syntax.number",
	type: "syntax.type",
	variable: "syntax.variable",
	delimiter: "syntax.punctuation_delimiter",
};

editor.defineConfigString("parser_root", {
	default: "",
	description: "The parser checkout. {parser} in a map entry names it.",
});
editor.defineConfigStringArray("map", {
	default: [".tgf=tgf {parser}/src/format/tgf/tgf.tgf"],
	description: "<extension>=<program> [<grammar>] [-- <words>], for "
		+ "example .json=json_grammar or .tgf=tgf /path/tgf.tgf. "
		+ "The words after -- come after highlight",
});
editor.defineConfigInteger("delay_ms", {
	default: 300,
	minimum: 0,
	maximum: 5000,
	description: "The wait after a change before the command runs again",
});

type Settings = { parser_root?: string; map?: string[]; delay_ms?: number };
type Token = { start: number; end: number; type: string };
type Command = { program: string; args: string[]; after: string[] };

function settings(): Settings {
	return (editor.getPluginConfig() as Settings | null) ?? {};
}

function extension_of(path: string): string {
	const name = path.slice(path.lastIndexOf("/") + 1);
	const dot = name.lastIndexOf(".");
	return dot > 0 ? name.slice(dot) : "";
}

// The command of the map entry for @p path, or null when no entry matches.
function command_for(path: string): Command | null {
	const ext = extension_of(path);
	if (!ext) return null;
	const s = settings();
	const root = (s.parser_root ?? "").replace(/\/+$/, "");
	for (const entry of s.map ?? []) {
		const eq = entry.indexOf("=");
		if (eq < 0 || entry.slice(0, eq).trim() !== ext) continue;
		const words = entry.slice(eq + 1).trim().split(/\s+/)
			.filter((w) => w.length > 0)
			.map((w) => w.split("{parser}").join(root || "."));
		const dashes = words.indexOf("--");
		const before = dashes < 0 ? words : words.slice(0, dashes);
		if (before.length === 0) return null;
		return { program: before[0], args: before.slice(1),
			after: dashes < 0 ? [] : words.slice(dashes + 1) };
	}
	return null;
}

// The newest change of each buffer. A run that ends after a newer change
// paints nothing. One counter for all buffers, so a reopened buffer id never
// takes the number of a run from before its close.
const generation = new Map<number, number>();
let last_generation = 0;
const warned = new Set<number>();
const tokens_of = new Map<number, Token[]>();
const text_warning = new Map<number, string>();

function warn_once(buffer_id: number, msg: string): void {
	if (warned.has(buffer_id)) return;
	warned.add(buffer_id);
	editor.setStatus("tgf_highlight: " + msg);
}

// Shows the first line of stderr only when it changes, so a run per key does
// not repeat it.
function warn_text(buffer_id: number, stderr: string): void {
	const line = stderr.split("\n").find((l) => l.trim()) ?? "";
	if (line && line !== text_warning.get(buffer_id))
		editor.setStatus("tgf_highlight: " + line);
	text_warning.set(buffer_id, line);
}

function parse_tokens(stdout: string): Token[] {
	const out: Token[] = [];
	for (const line of stdout.split("\n")) {
		if (!line.startsWith("{")) continue;
		try {
			const t = JSON.parse(line);
			if (typeof t.start === "number" && typeof t.end === "number"
				&& typeof t.type === "string") out.push(t);
		} catch (e) {
			// a line that is no token, for example a warning
		}
	}
	return out;
}

function paint(buffer_id: number, tokens: Token[]): void {
	editor.clearNamespace(buffer_id, NAMESPACE);
	for (const t of tokens) {
		const key = THEME_KEYS[t.type];
		// the command and the overlays both count bytes
		if (key) editor.addOverlay(buffer_id, NAMESPACE, t.start, t.end,
			{ fg: key });
	}
	tokens_of.set(buffer_id, tokens);
}

async function run(buffer_id: number, mine: number): Promise<void> {
	const path = editor.getBufferPath(buffer_id);
	const cmd = path ? command_for(path) : null;
	if (!cmd) return;
	const text = await editor.getBufferText(buffer_id);
	if (generation.get(buffer_id) !== mine) return;
	// spawnProcess gives the child no stdin, so the text goes through a file
	const input = editor.getTempDir() + "/tgf_highlight_" + buffer_id
		+ "_" + mine + extension_of(path);
	if (!editor.writeFile(input, text)) {
		warn_once(buffer_id, "cannot write " + input);
		return;
	}
	let result: SpawnResult;
	try {
		result = await editor.spawnProcess(cmd.program,
			[...cmd.args, "highlight", ...cmd.after, "-i", input]);
	} catch (e) {
		if (generation.get(buffer_id) === mine)
			warn_once(buffer_id, "cannot run " + cmd.program + ": " + String(e));
		return;
	} finally {
		editor.removePath(input);
	}
	if (generation.get(buffer_id) !== mine) return;
	if (result.exit_code !== 0) {
		const why = result.stderr.split("\n").find((l) => l.trim()) ?? "";
		warn_once(buffer_id, cmd.program + " exited with "
			+ result.exit_code + (why ? ": " + why : ""));
		return;
	}
	warn_text(buffer_id, result.stderr);
	paint(buffer_id, parse_tokens(result.stdout));
}

// Waits @p wait_ms, so a fast typist starts one process and not one per key.
async function schedule(buffer_id: number, wait_ms: number): Promise<void> {
	const mine = ++last_generation;
	generation.set(buffer_id, mine);
	try {
		if (wait_ms > 0) await editor.delay(wait_ms);
		if (generation.get(buffer_id) !== mine) return;
		await run(buffer_id, mine);
	} catch (e) {
		// an unhandled rejection stops every plugin, so it ends here
		if (generation.get(buffer_id) === mine) warn_once(buffer_id, String(e));
	}
}

function delay_ms(): number {
	const d = settings().delay_ms;
	return typeof d === "number" && d >= 0 ? d : 300;
}

registerHandler("tgf_highlight_opened", function (ev: { buffer_id: number }) {
	void schedule(ev.buffer_id, 0);
});
registerHandler("tgf_highlight_changed", function (ev: { buffer_id: number }) {
	void schedule(ev.buffer_id, delay_ms());
});
registerHandler("tgf_highlight_closed", function (ev: { buffer_id: number }) {
	generation.delete(ev.buffer_id);
	warned.delete(ev.buffer_id);
	tokens_of.delete(ev.buffer_id);
	text_warning.delete(ev.buffer_id);
});
registerHandler("tgf_highlight_refresh", function () {
	const id = editor.getActiveBufferId();
	warned.delete(id);
	void schedule(id, 0);
});

editor.on("after_file_open", "tgf_highlight_opened");
editor.on("after_insert", "tgf_highlight_changed");
editor.on("after_delete", "tgf_highlight_changed");
editor.on("buffer_closed", "tgf_highlight_closed");
editor.registerCommand("TGF Highlight Refresh",
	"run the highlight command of the current buffer again",
	"tgf_highlight_refresh", null);

// A script reads the tokens of a buffer through this, for a test.
editor.exportPluginApi("tgf_highlight", {
	tokens(buffer_id: number): Token[] {
		return tokens_of.get(buffer_id) ?? [];
	},
	command(path: string): Command | null {
		return command_for(path);
	},
});
