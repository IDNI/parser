#!/usr/bin/env node
/**
 * test_repl_browser.js - Browser parity: native tgf vs WASM browser REPL.
 *
 * Usage:
 *   node tests/repl/test_repl_browser.js <tgf_bin> <wasm_dir> <grammar_file> [cmd...]
 */

'use strict';

const http = require('http');
const fs   = require('fs');
const path = require('path');
const { execSync } = require('child_process');
const {
	POLL_INTERVAL_MS,
	readScreenText,
	waitForPrompt,
	countPrompts,
	waitForWasm,
	focusTerminal,
} = require('./browser_helpers');

const args = process.argv.slice(2);
if (args.length < 3) {
	console.error('Usage: test_repl_browser.js <tgf_bin> <wasm_dir> <grammar_file> [cmd...]');
	process.exit(2);
}

const TGF_BIN     = args[0];
const WASM_DIR    = path.resolve(args[1]);
const GRAMMAR_SRC = path.resolve(args[2]);
const COMMANDS    = args.length > 3 ? args.slice(3) : ['grammar', 'p x = 0 || y = 1', 'p x = 2', 'quit'];

const CMD_TIMEOUT_MS = 60000;

const TAU_CHROME_BIN = process.env.TAU_CHROME_BIN;
if (!TAU_CHROME_BIN) {
	console.error('TAU_CHROME_BIN is not set');
	process.exit(2);
}

// --- Native tgf (pipe mode) ---
function runNative() {
	const input = COMMANDS.join('\n') + '\n';
	try {
		// tau.tgf takes ~40s to load; allow generous headroom over that.
		return execSync(`"${TGF_BIN}" "${GRAMMAR_SRC}" repl -X 2>&1`, { input, timeout: 120000, encoding: 'utf-8' });
	} catch (e) {
		return e.stdout || '';
	}
}

// --- HTTP server ---
function startServer(rootDir) {
	return new Promise((resolve, reject) => {
		const server = http.createServer((req, res) => {
			const pathname = new URL(req.url, 'http://x').pathname;
			let fp = path.join(rootDir, pathname === '/' ? 'index.html' : pathname);
			if (!fp.startsWith(rootDir)) { res.writeHead(403); return res.end(); }
			res.setHeader('Cross-Origin-Opener-Policy', 'same-origin');
			res.setHeader('Cross-Origin-Embedder-Policy', 'require-corp');
			const mime = {
				'.html':'text/html', '.js':'application/javascript',
				'.wasm':'application/wasm', '.mjs':'application/javascript',
				'.css':'text/css', '.data':'application/octet-stream',
				'.tgf':'text/plain',
			}[path.extname(fp)] || 'application/octet-stream';
			let body;
			try { body = fs.readFileSync(fp); } catch (e) { res.writeHead(404); return res.end(); }
			res.writeHead(200, {'Content-Type': mime});
			res.end(body);
		});
		server.listen(0, '127.0.0.1', () => resolve({ server, port: server.address().port }));
		server.on('error', reject);
	});
}

// --- Browser WASM ---
// Only a failure prints this trace: the console, the page errors, and the
// time of each change of the screen or the threads.
const trace = [];
const pageErrors = [];
let failure = '';
let lastScreen = '';
let pageOpen = false;

async function runBrowser(port) {
	// puppeteer-core is ESM-only; import dynamically so this works on any node.
	const puppeteer = (await import('puppeteer-core')).default;
	const browser = await puppeteer.launch({
		headless: 'new',
		executablePath: TAU_CHROME_BIN,
		args: ['--no-sandbox', '--disable-setuid-sandbox'],
	});
	const page = await browser.newPage();
	pageOpen = true;
	const t0 = Date.now();
	const stamp = () => `${((Date.now() - t0) / 1000).toFixed(2)}s`;
	page.on('console', m => {
		if (m.text().includes('worker sent an error'))
			pageErrors.push('a worker of the page reported an error');
		trace.push(`${stamp()} console.${m.type()}: ${m.text()}`);
	});
	page.on('pageerror', e => {
		const message = e?.message ?? String(e);
		pageErrors.push(`the page reported an error: ${message}`);
		trace.push(`${stamp()} pageerror: ${message}`);
	});
	// A call to a crashed page does not end before the protocol timeout, so
	// the close ends it.
	page.on('error', e => {
		trace.push(`${stamp()} page crash: ${e.message}`);
		browser.close().catch(() => {});
	});

	await page.goto(`http://127.0.0.1:${port}/`, { waitUntil: 'networkidle2', timeout: 30000 });
	try {
		await waitForWasm(page);
	} catch (e) {
		console.error('WASM did not initialize');
		await browser.close();
		return '';
	}
	if (!await waitForPrompt(page)) {
		console.error('REPL did not show prompt in time');
		await browser.close();
		return '';
	}
	await focusTerminal(page);
	trace.push(`${stamp()} page errors at load: ${pageErrors.length}`);

	// Each command must finish. A command that stops fails the test, and the
	// later commands do not run.
	for (const cmd of COMMANDS) {
		const start = { text: await readScreenText(page),
			threads: await threadState(page), errors: pageErrors.length };
		const prompts = countPrompts(start.text);
		await page.keyboard.type(cmd);
		await page.keyboard.press('Enter');
		const finished = cmd === 'quit'
			? text => text.includes('Quit.')
			: text => countPrompts(text) > prompts;
		const stop = await waitForCommand(page, cmd, start, finished, stamp)
			.catch(e => `a call to the page failed: ${e.message}`);
		if (stop) {
			failure = `${cmd} - ${stop}`;
			trace.push(`${stamp()} ${cmd}: workers of the page `
				+ `${page.workers().length}`);
			break;
		}
	}

	// A page that stopped can give no screen any more.
	const screen = failure ? lastScreen : await readScreenText(page);

	await browser.close().catch(e => { if (!failure) throw e; });
	return screen;
}

async function threadState(page) {
	return page.evaluate(() => typeof PThread === 'undefined' ? null
		: { running: Object.keys(PThread.pthreads).length,
			unused: PThread.unusedWorkers.length });
}

function rowsEndingWith(text, tail) {
	return text.split('\n').filter(r => r.endsWith(tail)).length;
}

// Waits CMD_TIMEOUT_MS with no change of the screen or the threads, 3 times
// that in all. Gives '' at the expected text, else the case of the states.
// The time in the spinner row is a change.
async function waitForCommand(page, cmd, start, finished, stamp) {
	const startTime = Date.now();
	const base = start.threads;
	let lastText = null, lastThreads = '', lastChange = startTime;
	let spinnerDraws = new Set(), maxRunning = base ? base.running : 0;
	for (;;) {
		const text = lastScreen = await readScreenText(page);
		if (finished(text)) return '';
		const threads = await threadState(page);
		const now = Date.now();
		const row = text.slice(text.lastIndexOf('\n') + 1);
		if (row.includes('evaluating')) spinnerDraws.add(row);
		if (threads) maxRunning = Math.max(maxRunning, threads.running);
		if (text !== lastText || JSON.stringify(threads) !== lastThreads) {
			lastText = text;
			lastThreads = JSON.stringify(threads);
			lastChange = now;
			trace.push(`${stamp()} ${cmd}: threads ${lastThreads}, `
				+ `last row: ${row}`);
		}
		const bound = now - startTime >= 3 * CMD_TIMEOUT_MS;
		if (!bound && now - lastChange < CMD_TIMEOUT_MS) {
			await new Promise(r => setTimeout(r, POLL_INTERVAL_MS));
			continue;
		}
		const typed = rowsEndingWith(text, `tgf> ${cmd}`)
			> rowsEndingWith(start.text, `tgf> ${cmd}`);
		if (pageErrors.length > start.errors) return pageErrors[start.errors];
		if (bound) return 'the command still runs';
		if (!typed) return 'the page stopped before the command';
		if (spinnerDraws.size === 1 && base && maxRunning <= base.running)
			return 'the threads did not start';
		if (spinnerDraws.size > 1) return 'the loop stopped';
		return `no case fits (threads at the start ${JSON.stringify(base)}, `
			+ `last ${lastThreads}, spinner draws ${spinnerDraws.size})`;
	}
}

// --- Assertions ---
function assertContains(text, pattern, label) {
	if (!text.includes(pattern)) {
		console.error(`FAIL: ${label} - expected "${pattern}" not found`);
		return false;
	}
	console.error(`  ok: ${label}`);
	return true;
}

// --- Main ---
async function main() {
	console.error('Running native tgf...');
	const nativeRaw = runNative();

	const { server, port } = await startServer(WASM_DIR);
	console.error(`Server on port ${port}`);

	console.error('Running browser WASM...');
	const browserRaw = await runBrowser(port);
	server.close();

	// Strip ANSI for string matching
	const native  = nativeRaw.replace(/\x1b\[[0-9;]*m/g, '');
	const browser = browserRaw.replace(/\x1b\[[0-9;]*m/g, '');

	let ok = true;
	if (failure) {
		console.error(`FAIL: browser: ${failure}`);
		ok = false;
	}

	// Both must print grammar header
	ok &= assertContains(native, '@use char classes', 'native: grammar header');
	ok &= assertContains(browser, '@use char classes', 'browser: grammar header');

	// Both must parse "x = 0 || y = 1" successfully
	ok &= assertContains(native, 'parsed terminals', 'native: parsed terminals');
	ok &= assertContains(browser, 'parsed terminals', 'browser: parsed terminals');

	// Both must show failure for "x = 2"
	ok &= assertContains(native, 'Syntax Error', 'native: syntax error');
	ok &= assertContains(browser, 'Syntax Error', 'browser: syntax error');

	// Both must quit
	ok &= assertContains(native, 'Quit.', 'native: quit');
	ok &= assertContains(browser, 'Quit.', 'browser: quit');

	if (ok) {
		console.error('PASS: browser parity');
		process.exit(0);
	}
	console.error('--- browser screen ---');
	console.error(browser);
	console.error('--- native output ---');
	console.error(native);
	printTrace();
	console.error('FAIL: browser parity');
	process.exit(1);
}

function printTrace() {
	console.error('--- browser trace ---');
	console.error(trace.join('\n'));
}

main().catch(err => {
	console.error(`${pageOpen ? 'FAIL: browser: ' : ''}${err.message || err}`);
	if (pageOpen) printTrace();
	process.exit(1);
});
