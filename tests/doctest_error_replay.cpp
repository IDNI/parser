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

namespace {

std::string tree_text(cparser::result r) {
	if (!r.found) return "-";
	if (auto t = r.get_bintree()) return cparser::tree::get(t).print_to_str();
	return "forest " + std::to_string(r.count_trees());
}

// A reject with find_error runs the replay and reports the error. Without it,
// the reject gives the result of recognize_only, and an accept keeps its tree.
void check_no_error(cparser& p, const std::string& reject,
	const std::string& accept, cparser::parse_options po)
{
	INFO(reject);
	po.measure_counters = true;
	const auto on = p.parse(reject.data(), reject.size(), po);
	REQUIRE_FALSE(on.found);
	CHECK(counter(on, "error replay items") > 0);
	CHECK(on.report().has_error());
	auto recognize = po;
	recognize.recognize_only = true;
	const std::string want = error_text(
		p.parse(reject.data(), reject.size(), recognize));
	auto off = po;
	off.find_error = false;
	for (bool rec : { false, true }) {
		INFO(rec);
		off.recognize_only = rec;
		const auto r = p.parse(reject.data(), reject.size(), off);
		CHECK_FALSE(r.found);
		CHECK(counter(r, "error replay items") == 0);
		CHECK_FALSE(r.report().has_error());
		CHECK(r.parse_error.ctxt.empty());
		CHECK(error_text(r) == want);
	}
	off.recognize_only = false;
	for (bool lr0 : { true, false }) {
		INFO(lr0);
		unseekable_buffer buffer(reject);
		std::istream is(&buffer);
		auto stream = off;
		stream.lr0_states = lr0;
		const auto r = p.parse(is, stream);
		CHECK_FALSE(r.found);
		CHECK(counter(r, "error replay items") == 0);
		CHECK_FALSE(r.report().has_error());
	}
	for (const auto path : { parse_tree_path::bintree_path,
		parse_tree_path::forest_path })
	{
		auto with = po;
		with.tree_path = off.tree_path = path;
		const std::string want_tree = tree_text(
			p.parse(accept.data(), accept.size(), with));
		REQUIRE(want_tree != "-");
		CHECK(tree_text(p.parse(accept.data(), accept.size(), off))
			== want_tree);
	}
}

cparser::parse_options engine(bool first_sets, bool regular_scan, bool gc) {
	cparser::parse_options po;
	po.first_sets = first_sets, po.regular_scan = regular_scan;
	po.enable_gc = gc, po.lr0_states = false;
	return po;
}

} // namespace

TEST_CASE("a parse with no error search gives no error and the same tree") {
	CHECK(cparser::parse_options{}.find_error);
	const std::string ids = "@use char class alpha.\nstart => stmt+.\n"
		"stmt => id ';' | '(' stmt+ ')'.\n";
	SUBCASE("first sets") {
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, ids + "id => alpha alpha*.\n");
		cparser p(g, default_parser_options<char, char32_t>());
		check_no_error(p, "ab;a#", "ab;(cd;)", engine(true, false, false));
	}
	SUBCASE("a DFA scan") {
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, ids + "id => alpha alpha*.\n");
		cparser p(g, default_parser_options<char, char32_t>());
		check_no_error(p, "ab;a#", "ab;(cd;)", engine(false, true, false));
	}
	SUBCASE("a negation with the GC") {
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, ids + "id => alpha alpha* & ~kw.\n"
			"kw => \"if\".\n");
		cparser p(g, default_parser_options<char, char32_t>());
		check_no_error(p, "ab;if;", "ab;(cd;)", engine(false, false, true));
	}
	SUBCASE("a suffix test") {
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, "@use char classes any.\n"
			"start => s | 'x' start.\nq => 'b' | 'a' 'b'.\n"
			"any_run => null | any_run any.\n"
			"s => any_run & (any_run q).\n");
		REQUIRE(g.bind_options().has_value());
		REQUIRE_FALSE(g.suffix_tests().empty());
		cparser p(g, default_parser_options<char, char32_t>());
		check_no_error(p, "xa", "xab", engine(false, false, false));
	}
}

TEST_CASE("the option find-error sets the parse option") {
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "start => '(' start ')' | 'x'.\n");
	REQUIRE(g.bind_options().has_value());
	cparser p(g, default_parser_options<char, char32_t>());
	REQUIRE(p.bind_options().has_value());
	REQUIRE(repo.set("find-error", option_value(false)).has_value());
	auto r = p.parse("(x", 2);
	CHECK_FALSE(r.found);
	CHECK_FALSE(r.report().has_error());
	CHECK(r.parse_error.ctxt.empty());
	CHECK(p.parse("(x)", 3).get_bintree() != nullptr);
	REQUIRE(repo.set("find-error", option_value(true)).has_value());
	auto e = p.parse("(x", 2);
	CHECK_FALSE(e.found);
	CHECK(e.report().has_error());
	CHECK_FALSE(e.parse_error.ctxt.empty());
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

namespace {
const std::string neg_copy_grammar =
	"@use char classes alpha, digit, printable.\n"
	"start => \"s{\" _ mems \"}\".\n_ => null | ' '.\n"
	"mems => mem | mem _ mems.\nmem => body ';'.\nbody => decl & ~ehc.\n"
	"decl => \"enum \" name \" : \" num | \"int \" name.\n"
	"ehc => [any_run ' '] \"enum \" name \" : \" any_run.\n"
	"any_run => null | any_run printable.\n"
	"name => alpha | alpha name.\nnum => digit | digit num.\n";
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
			"Unexpected 'b' at 1:1 (1)" },
		// a failed copy of ~ehc from the empty _ reads before the rejected text
		{ neg_copy_grammar, "s{ enum E : 3;}",
			"Unexpected \"enum E : 3\" at 1:4 (4)" }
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

// The report names the rejected text, so the lines of the negated rule go.
TEST_CASE("a rejected text keeps only the lines of the positive reading") {
	for (bool derive : { true, false }) {
		INFO(derive);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, neg_copy_grammar);
		g.derive_char_classes(derive);
		cparser p(g, default_parser_options<char, char32_t>());
		const std::string in = "s{ enum E : 3;}";
		const auto r = p.parse(in.data(), in.size(), exact_options({}));
		REQUIRE_FALSE(r.found);
		bool num = false;
		for (const auto& e : r.parse_error.expv) {
			const std::string line = e.prod_nt + " =>" + e.prod_body;
			INFO(line);
			// a line of the conjunct ~ehc of body names ehc in its body only
			CHECK(line.find("ehc") == std::string::npos);
			CHECK(e.prod_nt != "any_run");
			num = num || (e.prod_nt == "num"
				&& e.prod_body.find("• digit") != std::string::npos);
		}
		CHECK(num);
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
