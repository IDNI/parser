#!/usr/bin/env node

// CommonJS smoke test for tauparser.js: load the module, then parse with a
// small grammar through the parser class.

const tauparserModule = require('./tauparser.js');

const grammar = '@use char classes digit.\n\nstart => num.\nnum   => digit+.\n';

function check(cond, label) {
	if (!cond) {
		console.error('FAIL ' + label);
		process.exit(1);
	}
	console.log('OK   ' + label);
}

check(typeof tauparserModule === 'function', 'the module is a factory');
tauparserModule().then((tauparser) => {
	const version = tauparser.version();
	check(version.startsWith('tauparser-js '), 'version: ' + version);

	const cycleGrammar = "start => a | 'q'. a => d & ~b. b => d & ~a. d => \"x\".";
	const grammarObject = new tauparser.grammar();
	check(grammarObject.from_tgf_string(cycleGrammar), 'grammar loads with a cycle');
	check(grammarObject.negation_cycles().includes('Negations can form a cycle'),
		'grammar reports negation cycles');

	const cycleParser = new tauparser.parser();
	check(cycleParser.from_tgf_string(cycleGrammar), 'parser loads with a cycle');
	check(cycleParser.negation_cycles().includes('Negations can form a cycle'),
		'parser reports negation cycles');

	const parser = new tauparser.parser();
	check(parser.from_tgf_string(grammar), 'the grammar loads');
	const ok = parser.parse('42');
	check(ok.found() && ok.get_bintree().text() === '42', 'parse("42") is found');
	check(!parser.parse('4x').found(), 'parse("4x") is not found');
	console.log('SMOKE TEST PASSED');
}).catch((err) => {
	console.error('EXCEPTION: ' + (err && err.stack ? err.stack : err));
	process.exit(1);
});
