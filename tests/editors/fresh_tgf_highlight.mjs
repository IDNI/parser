// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// A fake editor lets the real tgf binary test Fresh without its editor host.
// Usage: node fresh_tgf_highlight.mjs <tgf binary> <parser root>

import { spawn } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { pathToFileURL } from "node:url";

const [tgf, root] = process.argv.slice(2);
if (!tgf || !root) {
	console.error("usage: node fresh_tgf_highlight.mjs <tgf> <parser root>");
	process.exit(2);
}

let failed = 0;
function check(ok, what) {
	console.log((ok ? "  PASS: " : "  FAIL: ") + what);
	if (!ok) failed++;
}

// One fake editor for the plugin. Each buffer has a path and a text, and
// the overlays and status messages are kept for the checks.
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), "fresh_tgf_highlight_"));
const buffers = new Map();
const overlays = new Map();
const status = [];
const handlers = new Map();
const spawned = [];
let config = {
	parser_root: root,
	map: [".tgf=" + tgf + " {parser}/src/format/tgf/tgf.tgf",
		".json=" + tgf + " {parser}/src/format/json/json.tgf",
		".bad=/no/such/binary",
		".val=" + tgf + " {parser}/src/format/json/json.tgf -- -s value",
		".hv=" + tgf + " {parser}/tests/editors/head_variant.tgf"],
	delay_ms: 50,
};
let hold_next = null;
// A promise of a message: the next process fails with it, and runs nothing.
let fail_next = null;
let api = null;

const editor = {
	defineConfigString(_, o) { return o.default; },
	defineConfigStringArray(_, o) { return o.default; },
	defineConfigInteger(_, o) { return o.default; },
	getPluginConfig() { return config; },
	getBufferPath(id) { return buffers.get(id).path; },
	async getBufferText(id) { return buffers.get(id).text; },
	getTempDir() { return tmp; },
	writeFile(p, text) { fs.writeFileSync(p, text, "utf8"); return true; },
	removePath(p) { fs.rmSync(p, { force: true }); return true; },
	getActiveBufferId() { return 1; },
	setStatus(msg) { status.push(msg); },
	delay(ms) { return new Promise((r) => setTimeout(r, ms)); },
	on(event, name) { handlers.set(event, name); },
	registerCommand() { return true; },
	exportPluginApi(_, a) { api = a; return true; },
	clearNamespace(id) { overlays.set(id, []); return true; },
	addOverlay(id, _ns, start, end, o) {
		overlays.get(id).push({ start, end, fg: o.fg });
		return true;
	},
	spawnProcess(cmd, args) {
		spawned.push(args);
		const input = fs.readFileSync(args[args.length - 1], "utf8");
		const hold = hold_next;
		hold_next = null;
		const fail = fail_next;
		fail_next = null;
		if (fail) return fail.then((msg) => { throw new Error(msg); });
		return new Promise((resolve, reject) => {
			const child = spawn(cmd, args);
			let stdout = "", stderr = "";
			child.stdout.on("data", (d) => { stdout += d; });
			child.stderr.on("data", (d) => { stderr += d; });
			child.on("error", reject);
			child.on("close", async (code) => {
				if (hold) await hold;
				resolve({ stdout, stderr, exit_code: code, input });
			});
		});
	},
};
globalThis.getEditor = () => editor;
globalThis.registerHandler = (name, fn) => { globalThis[name] = fn; };

const plugin = path.join(root, "editors/fresh/tgf_highlight.ts");
await import(pathToFileURL(plugin).href);

const wait = (ms) => new Promise((r) => setTimeout(r, ms));
// Waits until no run is left: each spawn ends well within this.
async function settle() { await wait(1500); }
function fire(event, id) { globalThis[handlers.get(event)]({ buffer_id: id }); }

console.log("events");
check(handlers.get("after_file_open") === "tgf_highlight_opened",
	"after_file_open runs a highlight");
check(handlers.has("after_insert") && handlers.has("after_delete"),
	"an insert and a delete run it again");

console.log("a .tgf buffer from the default map form");
buffers.set(1, { path: "/x/a.tgf", text: "start => 'a' | \"bc\".\n" });
fire("after_file_open", 1);
await settle();
const tgf_overlays = overlays.get(1) ?? [];
check(tgf_overlays.length > 0, "tokens arrive: " + tgf_overlays.length);
check(tgf_overlays.every((o) => o.fg.startsWith("syntax.")),
	"each overlay uses a syntax theme key");
check(tgf_overlays.some((o) => o.fg === "syntax.string"),
	"a string literal is syntax.string");
check(api.tokens(1).length === tgf_overlays.length,
	"the plugin API gives the same tokens");

console.log("a JSON buffer, not saved, with a non-ASCII key");
buffers.set(2, { path: "/x/b.json", text: "{\"é\":[1,true]}" });
fire("after_file_open", 2);
await settle();
const json = overlays.get(2) ?? [];
// é is two bytes, so the key with its quotes is bytes 1 to 5
check(json.some((o) => o.start === 1 && o.end === 5
	&& o.fg === "syntax.string"), "the key is bytes 1 to 5");
check(json.some((o) => o.start === 9 && o.end === 13
	&& o.fg === "syntax.keyword"), "true is bytes 9 to 13, a keyword");
check(json.some((o) => o.fg === "syntax.number"), "1 is a number");

console.log("a burst of changes starts one run");
const before = spawned.length;
for (let i = 0; i < 5; i++) {
	buffers.get(2).text = "[" + "1,".repeat(i) + "null]";
	fire("after_insert", 2);
	await wait(5);
}
await settle();
check(spawned.length === before + 1, "one run for five changes");
check((overlays.get(2) ?? []).some((o) => o.fg === "syntax.keyword"
	&& o.start === 9), "the tokens of the last text");

console.log("an old run that ends late paints nothing");
let release;
hold_next = new Promise((r) => { release = r; });
buffers.get(2).text = "[1,true]";
fire("after_insert", 2);
await wait(300);
buffers.get(2).text = "[null,false]";
fire("after_insert", 2);
await settle();
release();
await settle();
const last = overlays.get(2) ?? [];
check(last.some((o) => o.start === 6 && o.end === 11
	&& o.fg === "syntax.keyword"), "false of the newer text stays");
check(!last.some((o) => o.start === 3 && o.end === 7),
	"true of the older text is not painted");

console.log("the words after -- come after highlight");
buffers.set(5, { path: "/x/e.val", text: "true" });
fire("after_file_open", 5);
await settle();
const words = spawned[spawned.length - 1];
check(JSON.stringify(words.slice(0, -1)) === JSON.stringify([
	root + "/src/format/json/json.tgf", "highlight", "-s", "value", "-i"]),
	"the order is <grammar> highlight -s value -i <file>: "
	+ words.join(" "));
check((overlays.get(5) ?? []).some((o) => o.start === 0 && o.end === 4
	&& o.fg === "syntax.keyword"), "true from the start value is a keyword");

console.log("a missing binary gives one message");
buffers.set(3, { path: "/x/c.bad", text: "x" });
fire("after_file_open", 3);
await settle();
fire("after_insert", 3);
await settle();
const bad = status.filter((s) => s.includes("/no/such/binary"));
check(bad.length === 1, "one message after two runs: " + bad.length);

console.log("an unknown head variant gives a warning and the default tokens");
const warning = "tgf_highlight: The grammar defines no such variant (name=v9)";
buffers.set(6, { path: "/x/f.hv", text: "@variant v1.\nabc\n" });
fire("after_file_open", 6);
await settle();
const known = overlays.get(6) ?? [];
check(known.length > 0, "the tokens of v1 arrive");
check(!status.some((s) => s.includes("no such variant")),
	"a known variant shows no warning");
buffers.set(7, { path: "/x/g.hv", text: "@variant v9.\nabc\n" });
fire("after_file_open", 7);
await settle();
check(status.includes(warning), "the warning is a status message");
check(JSON.stringify(overlays.get(7) ?? []) === JSON.stringify(known),
	"the tokens are the tokens of the default variant");

console.log("an old run of a closed buffer shows nothing in the reopened buffer");
let release_old;
hold_next = new Promise((r) => { release_old = r; });
buffers.set(8, { path: "/x/h.hv", text: "@variant v8.\nabc\n" });
fire("after_file_open", 8);
await wait(300);
fire("buffer_closed", 8);
buffers.set(8, { path: "/x/h.hv", text: "@variant v1.\nabc\n" });
fire("after_file_open", 8);
await settle();
release_old();
await settle();
check((overlays.get(8) ?? []).length > 0, "the reopened buffer gets its tokens");
check(!status.some((s) => s.includes("(name=v8)")),
	"the warning of the old run does not show");

console.log("an old failed run of a closed buffer shows nothing in the reopened buffer");
let reject_old;
fail_next = new Promise((r) => { reject_old = r; });
buffers.set(9, { path: "/x/i.hv", text: "@variant v1.\nabc\n" });
fire("after_file_open", 9);
await wait(100);
fire("buffer_closed", 9);
fire("after_file_open", 9);
await settle();
reject_old("OLD_RUN_REJECTION");
await settle();
check((overlays.get(9) ?? []).length > 0, "the reopened buffer gets its tokens");
check(!status.some((s) => s.includes("OLD_RUN_REJECTION")),
	"the failure of the old run does not show");

console.log("a file with no map entry runs nothing");
const count = spawned.length;
buffers.set(4, { path: "/x/d.txt", text: "x" });
fire("after_file_open", 4);
await settle();
check(spawned.length === count, "no run for .txt");

console.log("the temp files are removed");
check(fs.readdirSync(tmp).length === 0, "no file is left in " + tmp);
fs.rmSync(tmp, { recursive: true, force: true });

console.log(failed === 0 ? "all passed" : failed + " failed");
process.exit(failed === 0 ? 0 : 1);
