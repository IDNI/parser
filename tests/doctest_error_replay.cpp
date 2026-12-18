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
#include <random>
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
	// each line with its origin, which a level can merge away
	ss << "\n---";
	for (const auto& x : e.expv) {
		ss << '\n' << x.exp << ' ' << x.prod_nt << " =>" << x.prod_body
			<< ' ' << x.same_item << x.same_chain;
		for (const auto& b : x.bktrk)
			ss << " < " << b.prod_nt << " =>" << b.prod_body;
	}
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

// The result and the place of the error. The lines of the report name the
// rules, so they show one more rule above the start rule.
std::string place(const cparser::result& r) {
	if (r.found) return "found";
	const auto& e = r.parse_error;
	std::ostringstream ss;
	ss << e.loc << ' ' << e.line << ' ' << e.col << ' ' << e.end << ' '
		<< e.to_str(error_t::INFO_BASIC);
	return ss.str();
}

// Parses each case with its start rule, with the rule root above it, and with
// its start rule again. One parser object takes all three starts.
void check_root_cases(const std::vector<mode_case>& cases) {
	for (const auto& c : cases) {
		INFO(c.src);
		INFO(c.in);
		nonterminals<char, char32_t> nts;
		auto g = from_text(nts, "@use char class any.\n" + c.src
			+ "root => " + c.start + ".\n");
		cparser p(g, default_parser_options<char, char32_t>());
		const size_t start = *nts.find(c.start);
		std::vector<std::string> places;
		for (size_t s : { start, *nts.find("root"), start }) {
			const std::string got = check_all_modes(p, c.in, s, c.need);
			CHECK_MESSAGE(got.find(c.want) != std::string::npos, got);
			places.push_back(place(p.parse(c.in.data(), c.in.size(),
				mode_options(c.need, s))));
		}
		CHECK(places[0] == places[1]);
		CHECK(places[0] == places[2]);
		const auto span = p.parse_span(std::vector<char32_t>(c.in.begin(),
			c.in.end()), start, {}, {}, {});
		CHECK(place(span) == places[0]);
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

// Each pair of positions holds an e, so a replay from the start builds a
// set of the size of the input at each position.
TEST_CASE("the replay of a reject starts at the window of an ambiguous grammar") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "start => e.\ne => e '|' e | e '&' e | 'a'.\n");
	cparser p(g, default_parser_options<char, char32_t>());
	std::string in = "a&a";
	for (size_t k = 0; k != 300; ++k) in += "|a&a";
	in += ')';
	const std::string want = error_text(p.parse(in.data(), in.size(),
		exact_options({})));
	const std::string at = std::to_string(in.size() - 1);
	for (bool lr0 : { true, false }) for (bool stop : { true, false }) {
		INFO(lr0);
		INFO(stop);
		auto r = p.parse(in.data(), in.size(), { .measure_counters = true,
			.lr0_states = lr0, .stop_at_dead = stop });
		REQUIRE_FALSE(r.found);
		CHECK(r.parse_error.loc == in.size() - 1);
		CHECK(error_text(r) == want);
		const std::string text
			= r.parse_error.to_str(cparser::error::INFO_DETAILED);
		CHECK(text.substr(text.find('\n')) == "\n...expecting '|' due to "
			"(e => e • '|' e [0," + at + "])\n...expecting '&' due to "
			"(e => e • '&' e [0," + at + "])");
		if (!lr0) continue;
		const size_t positions = counter(r, "error replay positions");
		CHECK(positions > 0);
		CHECK(positions * 100 < in.size());
		const size_t replay = counter(r, "error replay items");
		CHECK(replay > 0);
		CHECK(replay * 50 < counter(r, "lr0 items of the entries"));
	}
}

// A rule with a negation is conjunctive, so the replay starts at 0 and the
// seed of a reject never runs. r waits from two origins, and the chain level
// keeps the lines of both, also of the conjunct that shares the back track.
TEST_CASE("a conjunctive rule with a negation keeps the exact text and tree") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "start => s+.\ns => p | q.\n"
		"p => 'x' r 'a'.\nq => 'x' 'y' r 'b'.\nr => w 'z' & ~k.\n"
		"w => w 'y' | 'y'.\nk => \"yz\".\n");
	cparser p(g, default_parser_options<char, char32_t>());
	std::string prefix;
	for (size_t k = 0; k != 300; ++k) prefix += "xyyza";
	// the second input ends in a span that only the negation rejects
	const std::string waits = prefix + "xyyy!", negated = prefix + "xyza";
	const std::string accept = "xyyzaxyyyzb";
	auto lines = [](const std::string& text) {
		size_t n = 0;
		for (size_t at = text.find("\n..."); at != std::string::npos;
			at = text.find("\n...", at + 1)) ++n;
		return n;
	};
	const std::string want_tree = tree_text(
		p.parse(accept.data(), accept.size(), exact_options({})));
	REQUIRE(want_tree != "-");
	for (const bool two_origins : { true, false }) {
		INFO(two_origins);
		const std::string& in = two_origins ? waits : negated;
		const std::string want = error_text(p.parse(in.data(), in.size(),
			exact_options({})));
		REQUIRE(want != "found");
		for (bool lr0 : { true, false }) for (bool gc : { false, true }) {
			INFO(lr0);
			INFO(gc);
			auto r = p.parse(in.data(), in.size(), {
				.measure_counters = true, .enable_gc = gc,
				.lr0_states = lr0 });
			REQUIRE_FALSE(r.found);
			CHECK(error_text(r) == want);
			CHECK(counter(r, "error replay positions") >= in.size());
			auto ok = p.parse(accept.data(), accept.size(),
				{ .enable_gc = gc, .lr0_states = lr0 });
			CHECK(tree_text(std::move(ok)) == want_tree);
			if (!two_origins) continue;
			const auto& e = r.parse_error;
			REQUIRE(e.expv.size() == 6);
			for (size_t k = 0; k != 6; ++k) {
				CAPTURE(k);
				CHECK(e.expv[k].same_item == (k % 2 == 1));
				CHECK_FALSE(e.expv[k].same_chain);
			}
			CHECK(lines(e.to_str(cparser::error::INFO_DETAILED)) == 3);
			CHECK(lines(e.to_str(cparser::error::INFO_ROOT_CAUSE)) == 6);
		}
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

// p and q share the prefix 'x' 'y', so r waits at one dot from two origins.
TEST_CASE("the chain level keeps a line for each chain of an item") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "start => p | q.\np => 'x' r 'a'.\n"
		"q => 'x' 'y' r 'b'.\nr => r 'y' | 'y'.\n");
	cparser p(g, default_parser_options<char, char32_t>());
	const std::string in = "xyyy!";
	const std::string want = error_text(p.parse(in.data(), in.size(),
		exact_options({})));
	const std::string head = "Syntax Error: Unexpected '!' at 1:5 (5): xyyy!";
	const std::string lines = "\n...expecting 'a' due to (p => 'x' r • 'a' "
		"[0,4])\n...expecting 'b' due to (q => 'x' 'y' r • 'b' [0,4])";
	for (bool lr0 : { true, false }) {
		INFO(lr0);
		auto r = p.parse(in.data(), in.size(), { .lr0_states = lr0 });
		REQUIRE_FALSE(r.found);
		CHECK(error_text(r) == want);
		const auto& e = r.parse_error;
		REQUIRE(e.expv.size() == 4);
		CHECK(e.to_str(cparser::error::INFO_BASIC) == head);
		CHECK(e.to_str(cparser::error::INFO_DETAILED) == head + lines
			+ "\n...expecting 'y' due to (r => r • 'y' [1,4])");
		CHECK(e.to_str(cparser::error::INFO_ROOT_CAUSE) == head
			+ "\n...expecting 'a' due to (p => 'x' r • 'a' [0,4])"
			"\n\t ..required from \"p\" in (start => • p [0,0])"
			"\n...expecting 'b' due to (q => 'x' 'y' r • 'b' [0,4])"
			"\n\t ..required from \"q\" in (start => • q [0,0])"
			"\n...expecting 'y' due to (r => r • 'y' [1,4])"
			"\n\t ..required from \"r\" in (p => 'x' • r 'a' [0,1])"
			"\n\t  ..required from \"p\" in (start => • p [0,0])"
			"\n...expecting 'y' due to (r => r • 'y' [2,4])"
			"\n\t ..required from \"r\" in (q => 'x' 'y' • r 'b' [0,2])"
			"\n\t  ..required from \"q\" in (start => • q [0,0])");
	}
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
			"d => a b.\n", "start", "xxx", "Unexpected 'x' at 1:1 (1)" },
		{ "start => 'x' & ~c.\nb => 'x' & c.\nc => d b.\nd => 'z' 'y'.\n"
			"d => 'y'.\n", "start", "yyzy", "Unexpected 'y' at 1:1 (1)" }
	});
}

// The chain of a copy of the negation starts in the window and goes on before
// it. It can end at the start rule, and then the copy is another reading.
TEST_CASE("the chain of a negation before the window gives one text in each "
	"mode")
{
	check_mode_cases({
		{ "a => a a & ~('x' any*) | null | 'x'.\na => 'y'.\n", "a", "yxxz",
			"Unexpected 'z' at 1:4 (4)" },
		{ "a => b 'x'.\nb => d 'y' c.\nc => 'x' d & ~(any* 'x' any*).\n"
			"c => 'x'.\nd => a | null.\nd => 'y'.\n", "a", "yyx",
			"Unexpected end of file at 1:4 (4)" },
		{ "a => d d | c d.\nb => a 'z' | 'y' & ~(any* 'x' any*).\n"
			"c => 'z'.\nc => 'x'.\nd => 'z' b & ~a | 'x' b 'z'.\n"
			"d => 'y'.\n", "a", "xxyzxyz",
			"Unexpected end of file at 1:8 (8)" },
		{ "a => 'z' & d.\na => 'z'.\nd => 'x' & ~('x' any*) | a a.\n"
			"a => ('x' | 'y')+.\n", "a", "yzx",
			"Unexpected end of file at 1:4 (4)" },
		{ "a => a d | 'z' & ~b.\na => 'z'.\nb => 'z'.\n"
			"d => a & 'y' | 'z'.\na => 'x'.\n", "a", "zxz",
			"Unexpected end of file at 1:4 (4)" },
		{ "a => b | null.\na => 'x'.\nb => a a & ~('x' any*).\n"
			"b => 'z'.\n", "a", "xzx",
			"Unexpected end of file at 1:4 (4)" }
	});
}

// The parse needs its start rule at the first position, also when only a
// conjunct of the start rule uses it there.
TEST_CASE("a rule above the start rule keeps the place of the error") {
	check_root_cases({
		// "yxx" parses, so the negation of "xx" stops nothing
		{ "a => a a & ~('x' any*) | null | 'x'.\na => 'y'.\n", "a", "yxxz",
			"Unexpected 'z' at 1:4 (4)" },
		{ "a => a a & ~('x' any*) | null | 'x'.\na => 'y'.\n", "a", "yxx",
			"found" },
		// the rule d reads "xx", so the negation of c stops nothing
		{ "a => b & ~c | d.\nb => 'x' 'x'.\nc => 'x' 'x'.\n"
			"d => 'x' 'x'.\n", "a", "xxz", "Unexpected 'z' at 1:3 (3)" },
		// only the negated conjunct uses the start rule
		{ "a => 'x' 'y' & ~(a 'y') | 'x'.\n", "a", "xy!",
			"Unexpected \"xy\" at 1:1 (1)" },
		{ "a => b & ~c.\nb => null.\nc => null.\n", "a", "",
			"at 1:1 (1)" },
		// The start rule after the empty _ is a part of the negation c
		// only, so it reads the text no other way.
		{ "a => 's' _ b ';' | w.\n_ => null | ' '.\nb => \"in\" & ~c.\n"
			"c => a \"in\".\nw => null | w ('i' | 'n' | ' ').\n", "a",
			"s in;", "Unexpected \"in\" at 1:3 (3)" }
	});
}

// The first sets leave out a rule that cannot start with the next character.
// The error report reads no first sets in its window, so it can meet the cycle
// of such a rule. The modes with no first sets meet the cycle in the parse.
TEST_CASE("the error report reads each row after a cycle of an unused rule") {
	// the input_pos of an error with no invalid input
	const std::string no_pos = std::to_string(SIZE_MAX);
	check_mode_cases({
		{ "a => d.\nb => 'x' & c.\nc => 'z' & ~c.\nd => b.\n", "a", "zx",
			"reject\n0 1 1 0 0 " + no_pos + "\n"
			"---\n"
			"Syntax Error: Unexpected 'z' at 1:1 (1): z\n"
			"---\n"
			"Syntax Error: Unexpected 'z' at 1:1 (1): z\n"
			"...expecting 'x' due to (b => • 'x' [0,0])\n"
			"...expecting c due to (b => • c [0,0])\n"
			"...expecting 'z' due to (c => • 'z' [0,0])\n"
			"...expecting __N_0 due to (c =>~(  • __N_0 ) [0,0])\n"
			"---\n"
			"Syntax Error: Unexpected 'z' at 1:1 (1): z\n"
			"...expecting 'x' due to (b => • 'x' [0,0])\n"
			"\t ..required from \"b\" in (d => • b [0,0])\n"
			"\t  ..required from \"d\" in (a => • d [0,0])\n"
			"...expecting c due to (b => • c [0,0])\n"
			"\t ..required from \"b\" in (d => • b [0,0])\n"
			"\t  ..required from \"d\" in (a => • d [0,0])\n"
			"...expecting 'z' due to (c => • 'z' [0,0])\n"
			"\t ..required from \"c\" in (b => • c [0,0])\n"
			"\t  ..required from \"b\" in (d => • b [0,0])\n"
			"\t   ..required from \"d\" in (a => • d [0,0])\n"
			"...expecting __N_0 due to (c =>~(  • __N_0 ) [0,0])\n"
			"\t ..required from \"c\" in (b => • c [0,0])\n"
			"\t  ..required from \"b\" in (d => • b [0,0])\n"
			"\t   ..required from \"d\" in (a => • d [0,0])\n"
			"---\n"
			"'x' b => • 'x' [0,0] 00 < d => • b [0,0]"
				" < a => • d [0,0]\n"
			"c b => • c [0,0] 00 < d => • b [0,0] < a => • d [0,0]\n"
			"'z' c => • 'z' [0,0] 00 < b => • c [0,0]"
				" < d => • b [0,0] < a => • d [0,0]\n"
			"__N_0 c =>~(  • __N_0 ) [0,0] 00 < b => • c [0,0]"
				" < d => • b [0,0] < a => • d [0,0]",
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
			"...expecting 'z' due to (a => 'z' • 'z' a [0,1])\n"
			"---\n"
			"'z' a => 'z' • 'z' a [0,1] 00", true, first_set_modes },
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
			"...expecting 'q' due to (s => p • 'q' [0,2])\n"
			"---\n"
			"'q' s => p • 'q' [0,2] 00", false, first_set_modes },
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

namespace {

// A grammar of the rules start, a, b, c and d. A positive conjunct that uses
// its own rule or an earlier one has a terminal, so no rule derives itself over
// one span and no input has an endless number of trees.
struct random_rules {
	std::mt19937 rng;
	bool looks = false;
	explicit random_rules(unsigned seed) : rng(seed) {
		looks = below(3) == 0;
	}
	// the modulo of the raw output is the same on every platform
	size_t below(size_t n) { return rng() % n; }
	std::string terminal() {
		return std::string("'") + "xyz"[below(3)] + "' ";
	}
	std::string sequence(size_t head) {
		std::string s;
		bool back = false, consumes = false;
		for (size_t n = 1 + below(3); n; --n) {
			if (looks && below(5) == 0) {
				const char* forms[] = { ">'x' ", "!>'x' ", "<'y' ",
					"<!'y' " };
				s += forms[below(4)];
			}
			if (below(2)) { s += terminal(), consumes = true; continue; }
			const size_t r = 1 + below(4);
			back = back || r <= head;
			s += std::string(1, "sabcd"[r]) + ' ';
		}
		return back && !consumes ? terminal() + s : s;
	}
	std::string conjunct(size_t head) {
		switch (below(4)) {
		case 0: return std::string("& ~") + "abcd"[below(4)] + ' ';
		case 1: return "& " + sequence(head);
		case 2: return "& ~(any* 'x' any*) ";
		default: return "& ~('x' any*) ";
		}
	}
	std::string text() {
		const std::string names[] = { "start", "a", "b", "c", "d" };
		std::string s = "@use char class any.\n";
		const bool lone = below(12) == 0;
		if (lone) s += std::string("start => ~") + "abcd"[below(4)] + ".\n";
		for (size_t h = lone; h != 5; ++h) {
			s += names[h] + " => ";
			for (size_t n = 1 + below(3); n; --n) {
				if (below(12) == 0) s += "null ";
				else {
					s += sequence(h);
					if (below(3) == 0) s += conjunct(h);
				}
				if (n != 1) s += "| ";
			}
			s += ".\n";
			// each rule can end
			if (h) s += names[h] + " => " + (looks && below(3) == 0
				? "!>'x' " : terminal()) + ".\n";
		}
		return below(3) ? s : s + "a => ('x' | 'y')+.\n";
	}
	std::string input() {
		std::string s;
		for (size_t n = below(9); n; --n) s += "xyzx!"[below(
			below(4) ? 4 : 5)];
		return s;
	}
};

} // namespace

TEST_CASE("random conjunctive grammars give one outcome in all modes") {
	size_t found = 0, rejects = 0, compared = 0;
	// A fixed range gives each run the same grammars and inputs.
	for (unsigned seed = 1301; seed <= 1460; ++seed) {
		random_rules r(seed);
		const std::string src = r.text();
		INFO(src);
		nonterminals<char, char32_t> nts;
		const bool presplit = r.below(2);
		auto gr = presplit
			? tgf<char, char32_t>::from_string_presplit(nts, src)
			: tgf<char, char32_t>::from_string(nts, src);
		if (!gr.has_value()) continue;
		auto g = std::move(gr).value();
		// With the first sets or the regular scan off, a parse can meet a
		// cycle that the option leaves out, so only the modes with both
		// options on agree on a grammar with a cycle warning.
		const auto& cycle_report = g.negation_cycles();
		const unsigned need = cycle_report.has_warning()
			&& !cycle_report.has_error()
				? first_set_modes | regular_scan_modes : 0;
		cparser p(g, default_parser_options<char, char32_t>());
		nonterminals<char, char32_t> root_nts;
		const std::string root_src = src + "s => start.\nt => a.\n";
		auto root_gr = presplit
			? tgf<char, char32_t>::from_string_presplit(root_nts, root_src)
			: tgf<char, char32_t>::from_string(root_nts, root_src);
		REQUIRE(root_gr.has_value());
		auto root_g = std::move(root_gr).value();
		cparser q(root_g, default_parser_options<char, char32_t>());
		for (size_t k = 0; k != 8; ++k) {
			const std::string in = r.input();
			INFO(in);
			const bool from_start = r.below(4);
			const size_t start = *nts.find(from_start ? "start" : "a");
			const std::string got = check_all_modes(p, in, start, need);
			++(got.starts_with("found") ? found : rejects);
			// Only a start rule can have negated conjuncts alone. A start
			// rule with no production gives the report no item.
			if (g.start_has_negation_only(g.nt(start))
				|| g.prod_ids_of_literal(g.nt(start)).empty()) continue;
			const size_t root = *root_nts.find(from_start ? "s" : "t");
			for (unsigned m : { need, all_modes - 1 }) {
				INFO(m);
				CHECK(place(q.parse(in.data(), in.size(),
					mode_options(m, root)))
					== place(p.parse(in.data(), in.size(),
						mode_options(m, start))));
			}
			++compared;
		}
	}
	CHECK(compared > 1000);
	CHECK(found > 100);
	CHECK(rejects > 100);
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

// l reads one or two x, and both chains of r go through the same item.
TEST_CASE("the chain level merges two origins with the same chain") {
	nonterminals<char, char32_t> nts;
	auto g = from_text(nts, "start => l r.\nl => 'x' | 'x' 'x'.\n"
		"r => r 'x' | 'x'.\n");
	cparser p(g, default_parser_options<char, char32_t>());
	const std::string in = "xxxx!";
	const std::string want = error_text(p.parse(in.data(), in.size(),
		exact_options({})));
	const std::string line = "\n...expecting 'x' due to (r => r • 'x' [1,4])";
	for (bool lr0 : { true, false }) {
		INFO(lr0);
		auto r = p.parse(in.data(), in.size(), { .lr0_states = lr0 });
		REQUIRE_FALSE(r.found);
		CHECK(error_text(r) == want);
		const auto& e = r.parse_error;
		REQUIRE(e.expv.size() == 2);
		CHECK(e.expv[1].prod_body == " r • 'x' [2,4]");
		CHECK((e.expv[1].same_item && e.expv[1].same_chain));
		const std::string text
			= e.to_str(cparser::error::INFO_ROOT_CAUSE);
		CHECK(text.substr(text.find('\n')) == line
			+ "\n\t ..required from \"r\" in (start => l • r [0,1])");
		const std::string detailed
			= e.to_str(cparser::error::INFO_DETAILED);
		CHECK(detailed.substr(detailed.find('\n')) == line);
	}
}
