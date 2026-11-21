// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "format/tgf.test/tgf_test.h"

#include <array>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>

using namespace idni;

namespace {

using cparser = idni::parser<char, char32_t>;
using error_t = cparser::error;

// The whole error report: each verbosity level and the position fields.
std::string error_text(const cparser::result& r) {
	if (r.found) return "found";
	const auto& e = r.parse_error;
	std::ostringstream ss;
	ss << e.loc << ' ' << e.line << ' ' << e.col << ' ' << e.end << ' '
		<< e.invalid_input << ' ' << e.input_pos;
	for (auto lv : { error_t::INFO_BASIC, error_t::INFO_DETAILED,
		error_t::INFO_ROOT_CAUSE })
		ss << "\n---\n" << e.to_str(lv);
	return ss.str();
}

grammar<char, char32_t> from_text(nonterminals<char, char32_t>& nts,
	const std::string& src)
{
	auto gr = tgf<char, char32_t>::from_string(nts, src);
	REQUIRE(gr.has_value());
	return std::move(gr).value();
}

// A span parse of the start rule, as span_trees() runs it.
cparser::result span_parse(cparser& p, nonterminals<char, char32_t>& nts,
	const std::string& span, std::optional<char32_t> after,
	cparser::parse_options po)
{
	return p.parse_span(std::vector<char32_t>(span.begin(), span.end()),
		*nts.find("start"), {}, after, po);
}

cparser::parse_options exact_options(cparser::parse_options po) {
	po.first_sets = po.regular_scan = po.lr0_states = false;
	return po;
}

// The regular scan reads t0 and n0 as tokens, and p nests, so the ends of n0
// reach the sets of p early.
const std::string early_ends_grammar = "t0 => ('b')+ | [\"yxc\"].\n"
	"n0 => (t0)+ 'b' | 'c' t0.\np => 'b' p 'c' | n0 | p n0.\nstart => (p)+.\n";
// q nests too, so its completion in the window reads the waiters of a set
// before the window.
const std::string early_ends_nested_grammar = "t0 => ('b')+ | [\"yxc\"].\n"
	"n0 => (t0)+ 'b' | 'c' t0.\nq => 'd' q 'e' | 'f'.\n"
	"p => 'b' p 'c' | n0 | p q.\nstart => (p)+.\n";

// A stream with no seek position keeps the terminals of the replay itself.
struct unseekable_buffer : std::stringbuf {
	using std::stringbuf::stringbuf;
	pos_type seekoff(off_type, std::ios_base::seekdir,
		std::ios_base::openmode) override { return pos_type(-1); }
	pos_type seekpos(pos_type, std::ios_base::openmode) override {
		return pos_type(-1);
	}
};

struct tally {
	size_t failed = 0;
};

// The text with no first sets and no regular scan comes from a parse with no
// replay, so the text of each other parse must equal it. With gc_modes, each
// parse runs with the GC on and off, and the exact parse with the GC off wins.
void check_text(cparser& p, const std::string& in, cparser::parse_options base,
	tally& t, bool gc_modes = false)
{
	auto exact = base;
	exact.first_sets = exact.regular_scan = exact.lr0_states = false;
	if (gc_modes) exact.enable_gc = false;
	const std::string want = error_text(p.parse(in.data(), in.size(), exact));
	if (want == "found") return;
	++t.failed;
	INFO(in);
	std::vector<bool> gcs{ base.enable_gc };
	if (gc_modes) gcs = { false, true };
	for (bool gc : gcs) {
		INFO(gc);
		base.enable_gc = gc;
		if (gc_modes) {
			exact.enable_gc = gc;
			CHECK(error_text(p.parse(in.data(), in.size(), exact)) == want);
		}
		for (bool lr0 : { true, false }) for (bool stop : { true, false }) {
			auto po = base;
			po.lr0_states = lr0, po.stop_at_dead = stop;
			INFO(lr0);
			INFO(stop);
			CHECK(error_text(p.parse(in.data(), in.size(), po)) == want);
		}
		for (bool lr0 : { true, false }) {
			unseekable_buffer buffer(in);
			std::istream is(&buffer);
			auto po = base;
			po.lr0_states = lr0;
			INFO(lr0);
			CHECK_MESSAGE(error_text(p.parse(is, po)) == want, "stream");
		}
	}
}

// The trees of an accept, or the error text of a reject and whether its report
// names a negation cycle.
std::string outcome(cparser::result r) {
	std::ostringstream ss;
	if (r.found) {
		ss << "found " << r.count_trees() << '\n';
		r.print_ambiguous_nodes(ss);
		if (!r.is_ambiguous())
			cparser::tree::get(r.get_bintree()).print(ss);
		return ss.str();
	}
	r.report().print(ss);
	const bool cycle = ss.str().find(
		idni::parser_strings::messages::negation_cycle_span)
			!= std::string::npos;
	return (cycle ? "cycle\n" : "reject\n") + error_text(r);
}

// Each bit of m sets one switch, and mode 0 is the exact parse.
constexpr unsigned all_modes = 32;
cparser::parse_options mode_options(unsigned m, size_t start) {
	cparser::parse_options po;
	po.start = start;
	po.lr0_states = m & 1, po.enable_gc = m & 2, po.first_sets = m & 4;
	po.regular_scan = m & 8, po.stop_at_dead = m & 16;
	return po;
}

// The switch of the first sets in a mode.
constexpr unsigned first_set_modes = 4;
// The switch of the regular scan in a mode.
constexpr unsigned regular_scan_modes = 8;

// Parses in with each mode that has each switch of need, and gives the outcome
// of the mode need. With need 0, that is the exact parse.
std::string check_all_modes(cparser& p, const std::string& in, size_t start,
	unsigned need = 0)
{
	const std::string want = outcome(p.parse(in.data(), in.size(),
		mode_options(need, start)));
	for (unsigned m = need + 1; m != all_modes; ++m) {
		if ((m & need) != need) continue;
		INFO(m);
		CHECK(outcome(p.parse(in.data(), in.size(),
			mode_options(m, start))) == want);
	}
	return want;
}

struct mode_case {
	std::string src, start, in;
	/// a part of the outcome
	std::string want;
	bool presplit = false;
	/// the switches that each compared mode has
	unsigned need = 0;
};

void check_mode_cases(const std::vector<mode_case>& cases) {
	for (const auto& c : cases) {
		INFO(c.src);
		INFO(c.in);
		nonterminals<char, char32_t> nts;
		const std::string src = "@use char class any.\n" + c.src;
		auto gr = c.presplit
			? tgf<char, char32_t>::from_string_presplit(nts, src)
			: tgf<char, char32_t>::from_string(nts, src);
		REQUIRE(gr.has_value());
		auto g = std::move(gr).value();
		cparser p(g, default_parser_options<char, char32_t>());
		const std::string got = check_all_modes(p, c.in,
			*nts.find(c.start), c.need);
		CHECK_MESSAGE(got.find(c.want) != std::string::npos, got);
	}
}

// Cuts of an input: each prefix of a short input, some prefixes of a long
// one, and the input with a byte 0x01 in it.
std::vector<std::string> cuts(const std::string& in, size_t count) {
	std::vector<std::string> out;
	const size_t step = in.size() <= count ? 1 : in.size() / count;
	for (size_t k = 0; k < in.size(); k += step) {
		out.push_back(in.substr(0, k));
		out.push_back(in.substr(0, k) + '\x01' + in.substr(k));
	}
	out.push_back(in + '\x01');
	return out;
}

// The test runner parses each row through this parser, so each row and its
// cuts get the check.
struct error_text_parser : cparser {
	using base_t = cparser;
	using base_t::parse;
	tally t;
	size_t cut_count;
	error_text_parser(grammar<char, char32_t>& g, size_t n)
		: base_t(g, default_parser_options<char, char32_t>()), cut_count(n) {}
	result parse(const char* data, size_t size, parse_options opts) {
		const std::string in(data, size);
		for (const auto& c : cuts(in, cut_count)) check_text(*this, c, opts, t);
		return base_t::parse(data, size, opts);
	}
};

} // namespace

#ifdef PROJECT_SOURCE_DIR
namespace {

grammar<char, char32_t> load(nonterminals<char, char32_t>& nts,
	const std::string& file, const std::string& variant = "")
{
	auto loaded = tgf<char, char32_t>::from_file(nts,
		std::string(PROJECT_SOURCE_DIR) + "/" + file);
	REQUIRE(loaded.has_value());
	auto g = std::move(loaded).value();
	if (!variant.empty()) REQUIRE_FALSE(g.set_variant(variant).has_error());
	return g;
}

std::string read_file(const std::string& file) {
	std::ifstream f(std::string(PROJECT_SOURCE_DIR) + "/" + file,
		std::ios::binary);
	REQUIRE(f.good());
	return { std::istreambuf_iterator<char>(f), {} };
}

} // namespace

TEST_CASE("a failed parse of a test row gives the text of the exact parse") {
	struct suite {
		std::string grammar, tests, variant;
	};
	const std::vector<suite> suites = {
		{ "src/format/tgf.test/tgf.test.tgf", "tests/tgf.test.tgf.test", "" },
		{ "src/format/treemr/treemr.tgf", "src/format/treemr/treemr.tgf.test", "" },
		{ "tests/fixtures/ambig_bc.tgf", "tests/ambig_bc.tgf.test", "" },
		{ "tests/fixtures/conj.tgf", "tests/conj.tgf.test", "" },
		{ "tests/fixtures/range.tgf", "tests/range.tgf.test", "" },
		{ "tests/fixtures/lookahead.tgf", "tests/lookahead.tgf.test", "" },
		{ "src/format/csv/csv.tgf", "tests/format/csv/csv.tgf.test", "" },
		{ "src/format/csv/csv.tgf", "tests/format/csv/csv-tab.tgf.test", "tab" },
		{ "src/format/json/json.tgf", "tests/format/json/json.tgf.test", "" },
		{ "src/format/json/json.tgf", "tests/format/json/json-nonfinite.tgf.test", "nonfinite" }
	};
	size_t failed = 0;
	for (const auto& s : suites) {
		INFO(s.tests);
		nonterminals<char, char32_t> nts;
		auto g = load(nts, s.grammar, s.variant);
		error_text_parser p(g, 12);
		std::vector<tgf_test<char, char32_t>::case_result> cases;
		tgf_test<char, char32_t>::run_from_file(p,
			std::string(PROJECT_SOURCE_DIR) + "/" + s.tests, &cases);
		CHECK(p.t.failed > 0);
		failed += p.t.failed;
	}
	std::cout << "failed rows and cuts: " << failed << '\n';
}

TEST_CASE("a failed parse of a cut document gives the text of the exact parse") {
	struct doc {
		std::string grammar, input;
		size_t cuts;
	};
	const std::vector<doc> docs = {
		{ "src/format/tgf/tgf.tgf", "tests/fixtures/tau.tgf", 10 },
		{ "src/format/json/json.tgf", "src/format/tgf_api.json/tgf_api.schema.json", 6 },
		{ "src/format/xml/xml.tgf", "tests/data/xml/rdf_mini.xml", 40 }
	};
	for (const auto& d : docs) {
		INFO(d.input);
		nonterminals<char, char32_t> nts;
		auto g = load(nts, d.grammar);
		cparser p(g, default_parser_options<char, char32_t>());
		tally t;
		for (const auto& c : cuts(read_file(d.input), d.cuts))
			check_text(p, c, {}, t);
		CHECK(t.failed > 0);
	}
}

#ifdef TAU_PARSER_MEASURE_COUNTERS
namespace {

size_t counter(const cparser::result& r, const std::string& key) {
	std::ostringstream os;
	r.report().print(os, term::colors(false));
	const std::string text = os.str();
	const size_t at = text.find(key + ":");
	if (at == std::string::npos) return 0;
	std::istringstream in(text.substr(at + key.size() + 1));
	size_t n = 0;
	in >> n;
	return n;
}

} // namespace

TEST_CASE("the replay of an error at the end reads the full chart only near it") {
	nonterminals<char, char32_t> nts;
	auto g = load(nts, "src/format/json/json.tgf");
	cparser p(g, default_parser_options<char, char32_t>());
	const std::string in = read_file(
		"src/format/tgf_api.json/tgf_api.schema.json") + '\x01';
	for (bool lr0 : { false, true }) {
		INFO(lr0);
		auto r = p.parse(in.data(), in.size(),
			{ .measure_counters = true, .lr0_states = lr0 });
		REQUIRE_FALSE(r.found);
		CHECK(r.parse_error.loc == in.size() - 1);
		const size_t replay = counter(r, "error replay items");
		CHECK(replay > 0);
		CHECK(replay * 100 < in.size());
		if (!lr0) {
			const size_t first = counter(r, "complete calls")
				+ counter(r, "predict calls") + counter(r, "scan calls");
			CHECK(replay * 100 < first);
		}
	}
}

// The end flag of a scan decides if its span covers the window, so a flag
// that differs in one engine gives that engine another window.
TEST_CASE("the recognizer and the item engine note a scan with one end flag") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "x => 'a'+.\nstart => x 'c' 'd' 'e'.\n");
	cparser p(g, default_parser_options<char, char32_t>());
	std::vector<size_t> replay;
	for (bool lr0 : { true, false }) {
		INFO(lr0);
		auto r = span_parse(p, nts, "aaacdq", 'z',
			{ .measure_counters = true, .lr0_states = lr0 });
		REQUIRE_FALSE(r.found);
		replay.push_back(counter(r, "error replay items"));
	}
	CHECK(replay[0] > 0);
	CHECK(replay[0] == replay[1]);
}

// The window starts with the last token, so the replay of a long span reads
// the full chart only near the error. The brackets keep the list from being
// one regular token.
TEST_CASE("a span parse on the recognizer path replays only the token at the error") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "x => 'a'+ ['b' 'b' 'b'].\nv => x | '[' l ']'.\n"
		"l => l ',' v | v.\nstart => v.\n");
	cparser p(g, default_parser_options<char, char32_t>());
	std::string span = "[";
	for (size_t k = 0; k != 1000; ++k) span += "a,";
	span += "aaaabbz";
	const std::string want = error_text(
		span_parse(p, nts, span, 'c', exact_options({})));
	for (bool lr0 : { true, false }) {
		INFO(lr0);
		auto r = span_parse(p, nts, span, 'c',
			{ .measure_counters = true, .lr0_states = lr0 });
		CHECK(error_text(r) == want);
		const size_t replay = counter(r, "error replay items");
		CHECK(replay > 0);
		CHECK(replay * 20 < span.size());
	}
}

// The error is not a negation tail, so the replay with the GC off reads the
// full chart only in the window. The brackets keep start from being regular.
TEST_CASE("a negation grammar with the GC replays only the window") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "@use char class alpha.\nstart => stmt+.\n"
		"stmt => id ';' | '(' stmt+ ')'.\nid => alpha alpha* & ~kw.\n"
		"kw => \"if\".\n");
	cparser p(g, default_parser_options<char, char32_t>());
	std::string in;
	for (size_t k = 0; k != 1000; ++k) in += "ab;";
	in += "a#";
	const std::string want = error_text(p.parse(in.data(), in.size(),
		exact_options({})));
	CHECK(want.find("Unexpected '#'") != std::string::npos);
	for (bool lr0 : { true, false }) {
		std::vector<size_t> replay;
		for (bool gc : { false, true }) {
			INFO(lr0);
			INFO(gc);
			auto r = p.parse(in.data(), in.size(), {
				.measure_counters = true, .enable_gc = gc,
				.lr0_states = lr0 });
			CHECK(error_text(r) == want);
			replay.push_back(counter(r, "error replay items"));
			CHECK(replay.back() > 0);
			CHECK(replay.back() * 20 < in.size());
		}
		CHECK(replay[0] == replay[1]);
	}
}

TEST_CASE("a grammar with no negation and the GC replays only the window") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "@use char class alpha.\nstart => stmt+.\n"
		"stmt => id ';' | '(' stmt+ ')'.\nid => alpha alpha*.\n");
	cparser p(g, default_parser_options<char, char32_t>());
	std::string in;
	for (size_t k = 0; k != 1000; ++k) in += "ab;";
	in += "a#";
	const std::string want = error_text(p.parse(in.data(), in.size(),
		exact_options({})));
	CHECK(want.find("Unexpected '#'") != std::string::npos);
	for (bool lr0 : { true, false }) {
		std::vector<size_t> replay;
		for (bool gc : { false, true }) {
			INFO(lr0);
			INFO(gc);
			auto r = p.parse(in.data(), in.size(), {
				.measure_counters = true, .enable_gc = gc,
				.lr0_states = lr0 });
			CHECK(error_text(r) == want);
			replay.push_back(counter(r, "error replay items"));
			CHECK(replay.back() > 0);
			CHECK(replay.back() * 20 < in.size());
		}
		CHECK(replay[0] == replay[1]);
	}
}

TEST_CASE("a negation grammar keeps its text with the GC in each mode") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "@use char class alpha.\nstart => stmt+.\n"
		"stmt => id ';' | '(' stmt+ ')'.\nid => alpha alpha* & ~kw.\n"
		"kw => \"if\".\n");
	cparser p(g, default_parser_options<char, char32_t>());
	std::string in;
	for (size_t k = 0; k != 1000; ++k) in += "ab;";
	in += "a#";
	const std::string want = error_text(p.parse(in.data(), in.size(),
		exact_options({})));
	for (bool fast : { true, false }) for (bool gc : { false, true }) {
		INFO(fast);
		INFO(gc);
		CHECK(error_text(p.parse(in.data(), in.size(), {
			.enable_gc = gc, .first_sets = fast,
			.regular_scan = fast })) == want);
	}
}
#endif
#endif

// The regular scan adds the ends of a token to a later set early, so the sets
// of the fast replay hold their waiters in another order than the exact parse.
TEST_CASE("a set with early token ends gives the text of the exact parse") {
	const std::vector<std::pair<std::string, std::string>> cases = {
		{ early_ends_grammar, "bbbcyxcq" },
		{ early_ends_nested_grammar, "bbbbdddfeeez" },
		{ early_ends_nested_grammar, "bbbdddfeeez" },
		{ early_ends_nested_grammar, "bbbbbdddddfeeeeez" }
	};
	for (const auto& [src, in] : cases) {
		INFO(src);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, src);
		cparser p(g, default_parser_options<char, char32_t>());
		tally t;
		check_text(p, in, {}, t, true);
		CHECK(t.failed == 1);
	}
}

// q is one scanned token, and its DFA dies when one conjunct dies. The exact
// parse keeps the items of each conjunct alive, also after a shorter end of
// the rule before q.
TEST_CASE("a scanned conjunction gives the text of the exact parse") {
	const std::vector<std::pair<std::string, std::vector<std::string>>>
		cases = {
		{ "t0 => ('b')+ | [\"yxc\"].\nn0 => (t0)+ 'b' | 'c' t0.\n"
			"q => n0 'z' & t0 n0 'z'.\np => 'b' p 'c' | n0 | p q.\n"
			"start => (p)+.\n", { "bbbcyxcq", "bbcbbq" } },
		{ "t0 => 'a'..'c' ('a'..'c')* \"aay\" | ('a'..'c')+ (\"cca\")+.\n"
			"t1 => 'c' | 'c' 'a'.\nt2 => ['c'] ['x'] 'y' | 'a'..'c' ('a')+.\n"
			"n0 => t1 t2.\nn1 => t1 t2 | t1 | (t0)+ t2.\n"
			"p => 'x' p 'c' | n0 | p n0 | p q.\nq => t1 n0 n0 & t0.\n"
			"start => (p)+.\n",
			{ "caxyxcabaaccaaaqaacaaacacacaaaacaycxxxcacxyccycacaaaaaacay"
				"ccaaaaacaxyccacaaaaaccaaaacacxycccxy" } }
	};
	for (const auto& [src, inputs] : cases) {
		INFO(src);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, src);
		cparser p(g, default_parser_options<char, char32_t>());
		for (const auto& in : inputs) {
			tally t;
			check_text(p, in, {}, t, true);
			CHECK(t.failed == 1);
		}
	}
}

// high => any & ~ascii rejects '/', but another alternative of ch reads it,
// so the error is the character where the parse fails.
TEST_CASE("a negation names the text only where it rejects the text") {
	const std::string ch = "ch => '\\x01'..'=' | '?'..'[' | ']'..'\\x7F' "
		"| high.\nhigh => any & ~ascii.\n";
	const std::string use = "@use char classes alpha, any, ascii.\n";
	const std::vector<std::array<std::string, 3>> cases = {
		{ use + "start => '<' ch* '>'.\n" + ch, "<http://a/\\x>",
			"Unexpected '\\\\' at 1:11 (11)" },
		{ use + "start => \"Ontology(\" full_iri ')'.\n"
			"full_iri => '<' iri_char* '>'.\n"
			"iri_char => '\\x01'..'=' | '?'..'[' | ']'..'\\x7F' | high.\n"
			"high => any & ~ascii.\n", "Ontology(<http://a/\\x>)",
			"Unexpected '\\\\' at 1:20 (20)" },
		{ use + "start => \"x\\n\" '<' ch* '>'.\n" + ch, "x\n<http://a/\\x>",
			"Unexpected '\\\\' at 2:11 (13)" },
		{ use + "start => id ' ' id.\nid => alpha+ & ~kw.\n"
			"kw => \"if\" | \"do\".\n", "if b", "Unexpected \"if\" at 1:1 (1)" },
		// id still waits for a digit after "if", so the negation stops nothing
		{ use + "@use char class digit.\nstart => id ' ' id.\n"
			"id => (alpha alpha digit) & ~kw.\nkw => \"if\".\n", "if b",
			"Unexpected ' ' at 1:3 (3)" },
		{ use + "@use char class digit.\nstart => id ' ' id.\n"
			"id => (alpha+ digit) & ~kw.\nkw => \"if\".\n", "if b",
			"Unexpected ' ' at 1:3 (3)" },
		// A fails at b, so only the negation reaches the sets after it
		{ "start => (A 'c' 'd') & ~(B 'c').\nA => 'a' | 'c'.\n"
			"B => 'b' | 'c'.\n", "bcx", "Unexpected 'b' at 1:1 (1)" },
		{ "start => (A 'c') & ~(B 'c').\nA => 'a' | 'c'.\n"
			"B => 'b' | 'c'.\n", "bc", "Unexpected 'b' at 1:1 (1)" },
		{ "start => (A 'c') & ~(B 'c').\nA => 'a' | 'c'.\n"
			"B => 'b' | 'c'.\n", "b", "Unexpected 'b' at 1:1 (1)" },
		// A and B both read c, so the negation rejects "cc"
		{ "start => (A 'c') & ~(B 'c').\nA => 'a' | 'c'.\n"
			"B => 'b' | 'c'.\n", "cc", "Unexpected \"cc\" at 1:1 (1)" },
		// The positive conjunct of id has more than one literal, so it
		// ends in its group only, where the negation drops it.
		{ use + "@use char class digit.\nstart => id ' ' id.\n"
			"id => alpha (alpha | digit | '_')* & ~kw.\nkw => \"if\".\n",
			"if b", "Unexpected \"if\" at 1:1 (1)" },
		{ use + "start => id ' ' id.\nid => alpha alpha* & ~kw.\n"
			"kw => \"if\".\n", "if b", "Unexpected \"if\" at 1:1 (1)" },
		{ use + "@use char class digit.\nstart => id ' ' id.\n"
			"id => alpha (alpha | digit | '_')* & ~kw.\n"
			"kw => \"if\" | \"do\".\n", "if b",
			"Unexpected \"if\" at 1:1 (1)" },
		{ use + "@use char class digit.\nstart => id ' ' id.\n"
			"id => alpha (alpha | digit | '_')* & ~kw.\n"
			"kw => \"if\" | \"do\".\n", "do b",
			"Unexpected \"do\" at 1:1 (1)" },
		{ use + "start => stmt+.\nstmt => id ';' '\\n'?.\n"
			"id => alpha alpha* & ~kw.\nkw => \"if\" | \"do\".\n",
			"a;\nif;", "Unexpected \"if\" at 2:1 (4)" },
		{ use + "start => id ' ' id.\nid => (alpha alpha*) & ~kw.\n"
			"kw => \"if\".\n", "if b", "Unexpected \"if\" at 1:1 (1)" },
		// the keyword is longer than the window of the fast replay
		{ use + "start => id ' ' id.\nid => alpha alpha* & ~kw.\n"
			"kw => \"while\".\n", "while b",
			"Unexpected \"while\" at 1:1 (1)" },
		// the negation reads past the window of the fast replay
		{ "start => (A 'c') & ~(B 'c'+).\nA => 'a' | 'c'.\n"
			"B => 'b' | 'c'.\n", "bcccccccccccc",
			"Unexpected 'b' at 1:1 (1)" },
		// B has a positive use too, but here only the negation reads it
		{ "start => (A 'c') & ~(B 'c') | 'z' B.\nA => 'a' | 'c'.\n"
			"B => 'b' | 'c'.\n", "bc", "Unexpected 'b' at 1:1 (1)" },
		// alpha has a positive use too, but only kw reads the second one
		{ "@use char class alpha.\nstart => id.\n"
			"id => (alpha 'q' 'r') & ~kw.\nkw => alpha alpha.\n", "ab!",
			"Unexpected 'b' at 1:2 (2)" },
		// a long chain of the shared rule B, in its positive use and in
		// the negation only
		{ "start => (A 'c') & ~(B 'c') | 'z' B 'd'.\nA => 'a' | 'c'.\n"
			"B => 'b' B | 'c'.\n", "zbbbbbbbbbbbbx",
			"Unexpected 'x' at 1:14 (14)" },
		{ "start => (A 'c') & ~(B 'c') | 'z' B 'd'.\nA => 'a' | 'c'.\n"
			"B => 'b' B | 'c'.\n", "bbbbbbbbbbbbcc",
			"Unexpected 'b' at 1:1 (1)" }
	};
	// With derived classes off, the __N_ items of the chart give the report.
	for (bool derive : { true, false })
	for (const auto& [src, in, want] : cases) {
		INFO(src);
		INFO(derive);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, src);
		g.derive_char_classes(derive);
		cparser p(g, default_parser_options<char, char32_t>());
		tally t;
		check_text(p, in, {}, t, true);
		CHECK(t.failed == 1);
		const auto r = p.parse(in.data(), in.size(), exact_options({}));
		const std::string basic
			= r.parse_error.to_str(cparser::error::INFO_BASIC);
		CHECK_MESSAGE(basic.find(want) != std::string::npos, basic);
	}
}

// A grow hook keeps the first chart for the report, so with the GC on the
// report reads the chart that the GC left.
TEST_CASE("a grow hook and the GC keep the basic text when the positive "
	"conjunct reaches the last set") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "@use char class alpha.\nstart => id.\n"
		"id => (alpha 'q' 'r') & ~kw.\nkw => alpha alpha.\n");
	auto o = default_parser_options<char, char32_t>();
	o.dynamic_grow_nts = { { g.nt("start").n(), g.nt("id").n() } };
	o.on_dynamic_grow = [](cparser::input&, size_t, size_t, size_t) {};
	cparser p(g, o);
	const std::string in = "ab!";
	for (bool gc : { false, true }) {
		INFO(gc);
		// the GC erases the waiter of the dead conjunct, so the root-cause
		// text can lose its chain
		const auto r = p.parse(in.data(), in.size(), { .enable_gc = gc });
		const std::string basic
			= r.parse_error.to_str(cparser::error::INFO_BASIC);
		CHECK_MESSAGE(basic.find("Unexpected 'b' at 1:2 (2)")
			!= std::string::npos, basic);
	}
}

// x has no base case, so its language is empty, but the item engine still
// advances its items.
TEST_CASE("a cycle with no base case gives the text of the exact parse") {
	const std::string q_rules = "q => 'c' 'd' x | 'y' 'y'.\n"
		"start => (p)+.\n";
	const std::vector<std::pair<std::string, std::string>> cases = {
		{ "x => 'a' x.\n" + q_rules + "p => 'b' p 'c' | p q 'z' "
			"| 'c' 'd' 'a' 'a' 'a' 'g' | 'c'.\n", "ccdaaaaq" },
		{ "x => 'a' w.\nw => 'b' x.\n" + q_rules + "p => 'b' p 'c' "
			"| p q 'z' | 'c' 'd' 'a' 'b' 'a' 'b' 'g' | 'c'.\n", "ccdabq" }
	};
	for (const auto& [src, in] : cases) {
		INFO(src);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, src);
		cparser p(g, default_parser_options<char, char32_t>());
		tally t;
		check_text(p, in, {}, t);
		CHECK(t.failed == 1);
	}
}

// The store folds each of these conjunctions to the empty language, but the
// item engine keeps the items of each conjunct.
TEST_CASE("a conjunction that the store folds gives the text of the exact parse") {
	const std::string p_rules = "p => 'b' p 'c' | p q 'z' "
		"| 'c' 'd' 'e' 'f' 'g' | 'c'.\nstart => (p)+.\n";
	const std::vector<std::pair<std::string, std::string>> cases = {
		{ "q => 'a' & 'b' & 'c' 'd' 'e' 'f' 'h'.\n" + p_rules, "ccdefq" },
		{ "q => 'c' 'd' 'e' 'f' 'h' & ~('c' 'd' 'e' 'f' 'h').\n" + p_rules,
			"cccdefhq" },
		{ "q => 'a' & 'b' & 'c' 'd' 'e' 'f' 'h'.\nq => 'y' 'y'.\n" + p_rules,
			"ccdefq" }
	};
	for (const auto& [src, in] : cases) {
		INFO(src);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, src);
		cparser p(g, default_parser_options<char, char32_t>());
		tally t;
		check_text(p, in, {}, t);
		CHECK(t.failed == 1);
	}
}

TEST_CASE("a failed span parse gives the text of the exact parse") {
	struct span_grammar {
		std::string src;
		std::vector<std::string> spans;
	};
	std::string long_span = "[";
	for (size_t k = 0; k != 200; ++k) long_span += "a,";
	long_span += "aaaabbz";
	const std::vector<span_grammar> grammars = {
		{ "x => 'a'+.\nstart => x 'c' 'd' 'e'.\n",
			{ "aaacdq", "aaacdeq", "aaacd" } },
		{ "x => 'a'+ ['b' 'b' 'b'].\nv => x | '[' l ']'.\n"
			"l => l ',' v | v.\nstart => v.\n",
			{ long_span, "[a,aaaabbz", "[a,[aab,a]", "[[a,a],aab" } },
		{ "w => 'a'+ !>'b'.\nstart => w 'c' w | w.\n",
			{ "aacaa", "aaca", "aac" } },
		{ early_ends_grammar, { "bbbcyxcq" } },
		{ early_ends_nested_grammar, { "bbbbdddfeeez" } }
	};
	const std::vector<std::optional<char32_t>> afters = {
		std::nullopt, U'b', U'c', U'z' };
	size_t failed = 0;
	for (const auto& sg : grammars) {
		INFO(sg.src);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, sg.src);
		cparser p(g, default_parser_options<char, char32_t>());
		for (const auto& span : sg.spans)
		for (const auto& cut : cuts(span, 12))
		for (const auto& after : afters) {
			const int after_code = after ? int(*after) : -1;
			INFO(cut);
			INFO(after_code);
			const auto want = span_parse(p, nts, cut, after,
				exact_options({}));
			if (want.found) continue;
			++failed;
			for (bool lr0 : { true, false })
			for (bool stop : { true, false }) {
				INFO(lr0);
				INFO(stop);
				cparser::parse_options po;
				po.lr0_states = lr0, po.stop_at_dead = stop;
				const auto r = span_parse(p, nts, cut, after, po);
				REQUIRE_FALSE(r.found);
				CHECK(error_text(r) == error_text(want));
			}
		}
	}
	CHECK(failed > 0);
	std::cout << "failed span parses: " << failed << '\n';
}

// The conjuncts of a rule can share no first character, so the rule never
// matches. Its items still live for some steps, and the report shows them.
TEST_CASE("each mode shows the items of conjuncts that share no first "
	"character")
{
	check_mode_cases({
		{ "start => a | d.\na => c.\nb => 'y' 'x'.\nc => b b & 'x'.\n"
			"d => b c.\n", "start", "yxy",
			"..required from \"c\" in (a => • c [0,0])\n"
			"\t   ..required from \"a\" in (start => • a [0,0])" },
		{ "start => a.\na => b.\nb => 'x' b & 'y'.\nb => 'z'.\n"
			"a => ('x' | 'y')+.\n", "start", "xxxz",
			"Unexpected end of file at 1:5 (5)" },
		{ "a => b.\nb => d.\nd => a & 'y'.\na => ('x' | 'y')+.\n", "a",
			"xyyz", "..required from \"a\" in (d => • a [0,0])" },
		{ "a => 'y' 'x' 'z' & c.\nc => a.\n", "a", "yxz",
			"..required from \"a\" in (c => • a [0,0])" },
		{ "a => c 'x'.\nb => null | 'y' b & 'z'.\nc => 'x' a | b.\n", "a",
			"xyyz", "Unexpected 'z' at 1:4 (4)" }
	});
}

// The recognizer with LR(0) states reaches a set where the item engine with
// first sets has no item, so the window of the replay is empty.
TEST_CASE("an error window with no item keeps the place of the error") {
	check_mode_cases({
		{ "start => d.\na => null.\nb => 'y' & ~(any* 'x' any*).\n"
			"d => a b.\n", "start", "xxx",
			"Unexpected 'x' at 1:1 (1)" },
		{ "start => 'x' & ~c.\nb => 'x' & c.\nc => d b.\nd => 'z' 'y'.\n"
			"d => 'y'.\n", "start", "yyzy",
			"Unexpected 'y' at 1:1 (1)" }
	});
}

// The first sets leave out a rule that cannot start with the next character.
// The error report reads no first sets in its window, so it can meet the cycle
// of such a rule. The modes with no first sets meet the cycle in the parse.
TEST_CASE("the error report reads each row after a cycle of an unused rule") {
	// the input_pos of an error with no invalid input
	const std::string no_pos = std::to_string(SIZE_MAX);
	const std::string head = "Syntax Error: Unexpected 'z' at 1:1 (1): z\n",
		x = "...expecting 'x' due to (b => • 'x' [0,0])\n",
		c = "...expecting c due to (b => • c [0,0])\n",
		z = "...expecting 'z' due to (c => • 'z' [0,0])\n",
		n = "...expecting __N_0 due to (c =>~(  • __N_0 ) [0,0])\n",
		of_b = "\t ..required from \"b\" in (d => • b [0,0])\n"
			"\t  ..required from \"d\" in (a => • d [0,0])\n",
		of_c = "\t ..required from \"c\" in (b => • c [0,0])\n"
			"\t  ..required from \"b\" in (d => • b [0,0])\n"
			"\t   ..required from \"d\" in (a => • d [0,0])\n";
	check_mode_cases({
		// each item of a conjunctive rule gives the lines of each conjunct
		{ "a => d.\nb => 'x' & c.\nc => 'z' & ~c.\nd => b.\n", "a", "zx",
			"reject\n0 1 1 0 0 " + no_pos + "\n"
			"---\n" + head + "---\n"
			+ head + x + x + c + c + z + z + n + n + "---\n"
			+ head + x + of_b + x + of_b + c + of_b + c + of_b
			+ z + of_c + z + of_c + n + of_c + n
			+ of_c.substr(0, of_c.size() - 1),
			false, first_set_modes },
		{ "start => 'x' d & b.\na => 'z' 'z' a | d | 'x'.\na => 'z'.\n"
			"b => b 'z' 'y' | b a a | 'y' 'x' & c.\nb => 'x'.\n"
			"c => 'z' & ~c.\nc => 'x'.\nd => 'y' | b b.\nd => 'z'.\n"
			"a => ('x' | 'y')+.\n", "a", "zxxyzxxz",
			"reject\n1 1 2 0 0 " + no_pos + "\n"
			"---\n"
			"Syntax Error: Unexpected 'x' at 1:2 (2): zx\n"
			"---\n"
			"Syntax Error: Unexpected 'x' at 1:2 (2): zx\n"
			"...expecting 'z' due to (a => 'z' • 'z' a [0,1])\n"
			"---\n"
			"Syntax Error: Unexpected 'x' at 1:2 (2): zx\n"
			"...expecting 'z' due to (a => 'z' • 'z' a [0,1])",
			true, first_set_modes },
		// The cycle is on the span of c. The group of p on the longer span
		// waits for r in the same call, and then it accepts.
		{ "s => p 'q'.\np => 'y' 'z' & r.\nr => 'y' 'z' & 'y' any.\n"
			"s => 'y' a.\na => d.\nb => 'x' & c.\nc => 'z' & ~c.\n"
			"d => b.\n", "s", "yz",
			"...expecting 'q' due to (s => p • 'q' [0,2])", false,
			first_set_modes },
		// The same with a chain: the group of p waits for r, r for t.
		{ "s => p 'q'.\np => 'y' w & r.\nw => 'z'.\n"
			"r => 'y' 'z' & 'y' t.\nt => 'z' & w.\n"
			"s => 'y' a.\na => d.\nb => 'x' & c.\nc => 'z' & ~c.\n"
			"d => b.\n", "s", "yz",
			"reject\n2 1 3 1 0 " + no_pos + "\n"
			"---\n"
			"Syntax Error: Unexpected end of file at 1:3 (3):"
				" yz\\0\n"
			"---\n"
			"Syntax Error: Unexpected end of file at 1:3 (3):"
				" yz\\0\n"
			"...expecting 'q' due to (s => p • 'q' [0,2])\n"
			"---\n"
			"Syntax Error: Unexpected end of file at 1:3 (3):"
				" yz\\0\n"
			"...expecting 'q' due to (s => p • 'q' [0,2])",
			false, first_set_modes },
		// With the first sets on and the regular scan off, the parse meets
		// the cycle of a, so only the modes with both options on agree.
		{ "s => any any & ~d.\na => d & ~a.\nb => a & 'x'.\n"
			"d => any* b.\nd => 'z'.\n", "s", "xz",
			"found 1\ns[0,2]\n\tany[0,1]\n\t\t'x'[0,1]\n"
			"\tany[1,2]\n\t\t'z'[1,2]\n", false,
			first_set_modes | regular_scan_modes },
		// each mode still fails on a cycle that the start needs
		{ "start => a.\na => d & ~b.\nb => d & ~a.\nd => 'x'.\n", "start",
			"x", "cycle\n" }
	});
}

// The first sets of the replay follow the enabled productions, and a second
// parser of one grammar makes its own.
TEST_CASE("a guard change and a second parser keep the text of each mode") {
	nonterminals<char, char32_t> nts;
	// d reads the input with each guard state, so the window keeps its items
	auto g = from_text(nts, "start => a | d.\na => f.\nb => 'y' 'x'.\n"
		"f => 'q'.\nf[more] => b b & 'x'.\nc => b 'q'.\nd => b c.\n");
	cparser p(g, default_parser_options<char, char32_t>());
	cparser q(g, default_parser_options<char, char32_t>());
	const size_t start = *nts.find("start");
	for (bool more : { false, true, false }) {
		INFO(more);
		if (more) g.productions_enable("more");
		else g.productions_disable("more");
		for (cparser* each : { &p, &q })
			CHECK((check_all_modes(*each, "yxy", start).find(
				"in (f => b • b [0,2])") != std::string::npos) == more);
	}
}
