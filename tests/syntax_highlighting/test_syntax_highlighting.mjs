#!/usr/bin/env node
/**
 * test_syntax_highlighting.mjs - Test TGF syntax highlighting WASM module.
 *
 * Usage:
 *   node tests/syntax_highlighting/test_syntax_highlighting.mjs <extension_root>
 *
 * <extension_root> is editors/vscode (or a copy of it). It must contain
 * wasm/syntax_highlighting.js, grammars/<langId>.tgf, grammars.json and
 * package.json.
 */

'use strict';

import { createRequire } from 'module';
import { readFileSync, existsSync } from 'fs';
import { resolve } from 'path';
const require = createRequire(import.meta.url);

const args = process.argv.slice(2);
if (args.length < 1) {
	console.error('Usage: test_syntax_highlighting.mjs <extension_root>');
	process.exit(2);
}

const EXT_ROOT  = resolve(args[0]);
const WASM_PATH = EXT_ROOT + '/wasm/syntax_highlighting.js';
const GRAMMARS_JSON = EXT_ROOT + '/grammars.json';
const PACKAGE_JSON  = EXT_ROOT + '/package.json';

if (!existsSync(WASM_PATH)) {
	console.error('WASM not found:', WASM_PATH);
	process.exit(1);
}
if (!existsSync(GRAMMARS_JSON)) {
	console.error('grammars.json not found:', GRAMMARS_JSON);
	process.exit(1);
}

const grammars = JSON.parse(readFileSync(GRAMMARS_JSON, 'utf8'));
const pkg = JSON.parse(readFileSync(PACKAGE_JSON, 'utf8'));

const HL = await require(WASM_PATH)();

let passed = 0, failed = 0;
function check(desc, cond) {
	if (cond) { console.log(`  PASS: ${desc}`); passed++; }
	else      { console.log(`  FAIL: ${desc}`); failed++; }
}

// --- test: every key of grammars.json is a contributed language ---
console.log('--- package.json contributes every grammars.json language ---');
const contributedIds = new Set(
	(pkg.contributes && pkg.contributes.languages || []).map(l => l.id));
for (const langId of Object.keys(grammars))
	check(`${langId} contributed in package.json`, contributedIds.has(langId));

// --- test: bundled grammar file exists for every grammars.json language ---
console.log('\n--- bundled grammar files ---');
for (const langId of Object.keys(grammars))
	check(`grammars/${langId}.tgf exists`,
		existsSync(resolve(EXT_ROOT, 'grammars', `${langId}.tgf`)));

// --- test: grammar compilation (skip grammars whose file doesn't exist) ---
console.log('\n--- grammar compilation ---');
const compiled = {}; // langId -> { hl, path }
for (const langId of Object.keys(grammars)) {
	const grammarPath = resolve(EXT_ROOT, 'grammars', `${langId}.tgf`);
	if (!existsSync(grammarPath)) {
		console.log(`  SKIP: ${langId} (${grammarPath} does not exist)`);
		continue;
	}
	const src = readFileSync(grammarPath, 'utf8');
	const hl = new HL.syntax_highlighting(src);
	if (hl.good()) {
		console.log(`  PASS: ${langId} (${grammarPath}, ${src.length} bytes)`);
		passed++;
		compiled[langId] = { hl, path: grammarPath };
	} else {
		console.log(`  FAIL: ${langId} - ${hl.diagnostics()}`);
		failed++;
		hl.delete();
	}
}

// --- test: tokenization, one sample per compiled grammar ---
console.log('\n--- tokenization ---');
const samples = {
	'tgf':          'start => expr.\nexpr => digit+.\n',
	'tgf-test':     '# Tests the csv.tgf grammar with the header, comma and crlf productions.\n\nstart : "a,b\\r\\n1,2", "\\"a\\",b\\r\\n1,2".\n\nstart > file > ^ header record $ : "a,b\\r\\n1,2".\n',
	'tgf-csv':      'name,age\nAlice,30\n',
	'tgf-json':     '{"key": [1, 2]}',
	'tgf-treemr':   null,
	'tgf-tgf_repl': 'parse "hi". set tt on. get s',
};
for (const [langId, { hl }] of Object.entries(compiled)) {
	const input = samples[langId];
	if (input == null) {
		console.log(`  SKIP: ${langId} (no sample defined)`);
		continue;
	}
	const raw = hl.get_tokens(input);
	const ct = raw.size();
	raw.delete();
	check(`${langId} -> ${ct / 5} tokens`, ct > 0);
}

// --- test: nonterminal classification agrees with tgf.tgf's @highlight block ---
// checks each nonterminal's reported highlight type against tgf.tgf's own @highlight block
console.log('\n--- nt classification (tgf.tgf) ---');
if (compiled['tgf']) {
	const hl = compiled['tgf'].hl;
	const ntCount = hl.nt_count();
	const checks = [
		['dir_sym', 'keyword'],
		['sym', 'variable'],
		['comment', 'comment'],
		['terminal_string', 'string'],
		['terminal_char', 'string'],
		['escaped_s', 'number'],
		['escaped_c', 'number'],
		['terminal_hex', 'number'],
		['alternation', 'operator'],
		['directive_token', 'type'],
	];
	for (const [name, expect] of checks) {
		let id = -1;
		for (let i = 0; i < ntCount; i++) {
			if (hl.get_nt_name(i) === name) { id = i; break; }
		}
		const type = id === -1 ? '(not found)' : hl.get_nt_type(id);
		check(`nt "${name}" -> ${expect} (got ${type})`, type === expect);
	}
} else {
	console.log('  SKIP: tgf.tgf did not compile');
}

// --- test: nonterminal classification agrees with tgf.test.tgf's @highlight block ---
console.log('\n--- nt classification (tgf.test.tgf) ---');
if (compiled['tgf-test']) {
	const hl = compiled['tgf-test'].hl;
	const ntCount = hl.nt_count();
	const checks = [
		['comment', 'comment'],
		['entry_terminator', 'delimiter'],
	];
	for (const [name, expect] of checks) {
		let id = -1;
		for (let i = 0; i < ntCount; i++) {
			if (hl.get_nt_name(i) === name) { id = i; break; }
		}
		const type = id === -1 ? '(not found)' : hl.get_nt_type(id);
		check(`nt "${name}" -> ${expect} (got ${type})`, type === expect);
	}
} else {
	console.log('  SKIP: tgf.test.tgf did not compile');
}

for (const { hl } of Object.values(compiled)) hl.delete();

// The type of each token of src, as "text:type" words.
function tokenWords(hl, src) {
	const types = [];
	const legend = HL.get_token_types();
	for (let i = 0; i < legend.size(); i++) types.push(legend.get(i));
	const raw = hl.get_tokens(src);
	const out = [];
	let line = 0, col = 0;
	const lines = src.split('\n');
	for (let i = 0; i < raw.size(); i += 5) {
		const dl = raw.get(i), dc = raw.get(i + 1);
		if (dl === 0) col += dc; else { line += dl; col = dc; }
		out.push(lines[line].substr(col, raw.get(i + 2)) + ':'
			+ types[raw.get(i + 3)]);
	}
	raw.delete();
	return out.join(' ');
}

// --- test: set_option gives the grammar options of the tgf tool ---
console.log('\n--- set_option ---');
{
	const hl = new HL.syntax_highlighting(
		'@dynamic tn defaults v.\n@highlight keyword : tn; comment : word.\n'
		+ 'start => tn.\nother => word.\nword => "b".\n');
	check('the grammar compiles', hl.good());
	check('w is no keyword before --dynamic', tokenWords(hl, 'w') !== 'w:keyword');
	check('set_option dynamic gives ""', hl.set_option('dynamic', 'tn=v,tn=w') === '');
	check('w is a keyword after --dynamic', tokenWords(hl, 'w') === 'w:keyword');
	check('set_option start gives ""', hl.set_option('start', 'other') === '');
	check('b is a comment after -s other', tokenWords(hl, 'b') === 'b:comment');
	const why = hl.set_option('no-such-option', 'x');
	check('an unknown option gives its report: ' + why.trim(), why !== '');
	hl.delete();
}

// --- test: the head of a text selects the variant of the tokens ---
console.log('\n--- highlight variant ---');
{
	const hl = new HL.syntax_highlighting(
		'@use char class alpha, alnum, space, any.\n'
		+ '@variants v1: g1; v2: g2.\n@variant v1.\n'
		+ '@highlight keyword: word_a; string: word_b.\n'
		+ '@highlight variant: head, directive > (key > "variant") % (value).\n'
		+ 'start => _ [ directive _ ] item (_ item)* _.\n'
		+ "head => _ [ directive ] [ rest ].\nrest => any+ & ~('@' any*).\n"
		+ "directive => '@' key ' ' value '.'.\n"
		+ 'key => "variant" | "other".\nvalue => alnum+.\n'
		+ 'item[g1] => word_a.\nitem[g2] => word_b.\n'
		+ 'word_a => alpha+.\nword_b => alpha+.\n_ => space*.\n');
	check('the grammar compiles', hl.good());
	check('abc is a keyword with no head', tokenWords(hl, 'abc') === 'abc:keyword');
	check('no text diagnostics with no head', hl.text_diagnostics() === '');
	check('@variant v2 makes abc a string',
		tokenWords(hl, '@variant v2.\nabc').endsWith('abc:string'));
	check('@variant v9 keeps abc a keyword',
		tokenWords(hl, '@variant v9.\nabc').endsWith('abc:keyword'));
	const why = hl.text_diagnostics();
	check('@variant v9 gives a text diagnostic: ' + why.trim(),
		why.includes('v9'));
	check('the next text clears the text diagnostics',
		tokenWords(hl, 'abc') === 'abc:keyword' && hl.text_diagnostics() === '');
	check('the grammar diagnostics stay', !hl.diagnostics().includes('v9'));
	hl.delete();
}

// --- test: the setting tgf.extraGrammars ---
console.log('\n--- tgf.extraGrammars ---');
const EXTRA_JS = EXT_ROOT + '/out/extra_grammars.js';
if (existsSync(EXTRA_JS)) {
	const { parseExtraGrammars, entryForFile, compileExtraGrammar }
		= require(EXTRA_JS);
	const r = parseExtraGrammars([
		{ language: 'tau', extensions: ['.tau'], grammar: 'parser/tau.tgf',
			start: 'spec_multiline',
			dynamic: ['type_name=tau', 'type_name=bv'],
			options: { 'highlight-auto': 'true' } },
		{ language: 'x', extensions: ['tau'], grammar: '/g.tgf' },
		{ language: 'y', extensions: ['.y'] },
	], '/ws');
	check('one entry is complete', r.entries.length === 1);
	check('two entries give a message each', r.errors.length === 2);
	const e = r.entries[0];
	check('a relative grammar starts at the workspace folder',
		e && e.grammar === '/ws/parser/tau.tgf');
	check('the options keep the order start, dynamic, options',
		e && JSON.stringify(e.options) === JSON.stringify([
			['start', 'spec_multiline'],
			['dynamic', 'type_name=tau,type_name=bv'],
			['highlight-auto', 'true']]));
	check('${workspaceFolder} is the workspace folder',
		parseExtraGrammars([{ language: 'a', extensions: ['.a'],
			grammar: '${workspaceFolder}/a.tgf' }], '/ws')
			.entries[0].grammar === '/ws/a.tgf');
	check('a relative grammar with no folder gives a message',
		parseExtraGrammars([{ language: 'a', extensions: ['.a'],
			grammar: 'a.tgf' }], undefined).errors.length === 1);
	const pick = entryForFile([{ id: 1, extensions: ['.test'] },
		{ id: 2, extensions: ['.tgf.test'] }], '/x/a.tgf.test');
	check('the longest extension wins', pick && pick.id === 2);
	check('a file of no extension has no entry',
		entryForFile([{ extensions: ['.tau'] }], '/x/a.txt') === undefined);

	// Use the reload path so the test also checks option setup.
	const files = {
		'/g/dyn.tgf': '@dynamic tn defaults v.\n@highlight keyword : tn.\n'
			+ 'start => tn.\n',
		'/g/bad.tgf': 'start => .',
	};
	const read = (f) => {
		if (!(f in files)) throw new Error('ENOENT ' + f);
		return files[f];
	};
	const entry = (grammar, options) =>
		({ language: 'd', extensions: ['.d'], grammar, options });
	const ok = compileExtraGrammar(HL,
		entry('/g/dyn.tgf', [['dynamic', 'tn=w']]), read);
	check('a grammar with its options compiles', 'hl' in ok);
	if ('hl' in ok) {
		check('the option applies: w is a keyword',
			tokenWords(ok.hl, 'w') === 'w:keyword');
		ok.hl.delete();
	}
	files['/g/dyn.tgf'] = '@dynamic tn defaults v.\n@highlight comment : tn.\n'
		+ 'start => tn.\n';
	const again = compileExtraGrammar(HL,
		entry('/g/dyn.tgf', [['dynamic', 'tn=w']]), read);
	check('a changed file gives the new types: w is a comment',
		'hl' in again && tokenWords(again.hl, 'w') === 'w:comment');
	if ('hl' in again) again.hl.delete();
	const missing = compileExtraGrammar(HL, entry('/g/no.tgf', []), read);
	check('a missing file gives "cannot read": ' + missing.error,
		(missing.error ?? '').startsWith('cannot read the grammar'));
	const bad = compileExtraGrammar(HL, entry('/g/bad.tgf', []), read);
	check('a bad grammar gives "FAILED to compile"',
		(bad.error ?? '').startsWith('FAILED to compile'));
	const opt = compileExtraGrammar(HL,
		entry('/g/dyn.tgf', [['start', 'nosuch']]), read);
	check('a bad option gives its name: ' + (opt.error ?? '').trim(),
		(opt.error ?? '').startsWith('option start nosuch'));
} else {
	console.log(`  FAIL: ${EXTRA_JS} is missing, compile the extension`);
	failed++;
}

// --- result ---
console.log(`\n${passed} passed, ${failed} failed`);
process.exit(failed > 0 ? 1 : 0);
