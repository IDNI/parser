// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The option stop-at-dead: a failed parse stops at the first position where
// no item is alive, and it gives the same error as a parse of the whole input.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "utility/diagnostics.h"

#include <cstdlib>
#include <regex>
#include <sstream>
#include <streambuf>
#include <string>
#include <vector>

using namespace std;
using namespace idni;

namespace {

using info = parser<char>::error::info_lvl;

grammar<char> load(nonterminals<char>& nts, const string& src) {
	auto gr = tgf<char>::from_string(nts, src);
	ostringstream rep;
	gr.report().print(rep);
	INFO(rep.str());
	REQUIRE(gr.has_value());
	return std::move(gr).value();
}

struct loaded {
	nonterminals<char> nts;
	grammar<char> g;
	explicit loaded(const string& src) : g(load(nts, src)) {}
};

parser<char>::parse_options opts(bool stop, bool lr0 = true,
	bool first_sets = true)
{
	parser<char>::parse_options o;
	o.stop_at_dead = stop, o.lr0_states = lr0, o.first_sets = first_sets;
	return o;
}

// The error of a parse at each verbosity level, and its report.
struct error_view {
	bool found = false, end = false;
	size_t loc = 0, line = 0, col = 0;
	string basic, detailed, root_cause, report;
	bool operator==(const error_view&) const = default;
};

template <typename R>
error_view view(const R& r) {
	const auto& e = r.parse_error;
	return { r.found, e.end, e.loc, e.line, e.col,
		e.to_str(info::INFO_BASIC), e.to_str(info::INFO_DETAILED),
		e.to_str(info::INFO_ROOT_CAUSE),
		string(r.report().first_error_message()) };
}

ostream& operator<<(ostream& os, const error_view& v) {
	return os << "found=" << v.found << " loc=" << v.loc << " end=" << v.end
		<< "\n" << v.root_cause << "\n" << v.report;
}

const string items_grammar =
	"start => item*.\n"
	"item => 'a' | 'b' 'c' | '\\n'.\n";

// The error at byte 10, then many bytes that the grammar accepts.
string error_at_10(size_t tail) { return "aaaaaaaaab" + string(tail, 'a'); }

constexpr size_t megabyte = size_t{ 1 } << 20;

// A stream buffer with no buffer of its own, so each read reaches it.
struct counting_buf : streambuf {
	string s;
	size_t pos = 0;
	explicit counting_buf(string text) : s(std::move(text)) {}
	int_type underflow() override {
		return pos < s.size() ? traits_type::to_int_type(s[pos])
			: traits_type::eof();
	}
	int_type uflow() override {
		return pos < s.size() ? traits_type::to_int_type(s[pos++])
			: traits_type::eof();
	}
};

// The value of a counter in the printed report of a parse.
[[maybe_unused]] size_t counter(const diagnostics::report& rep,
	const string& name)
{
	ostringstream os;
	rep.print(os);
	const string text = os.str();
	smatch m;
	const regex re(name + R"re(:\s+(\d+))re");
	return regex_search(text, m, re) ? stoul(m[1]) : 0;
}

void set_env(const char* name, const char* value) {
#ifdef _WIN32
	REQUIRE(_putenv_s(name, value ? value : "") == 0);
#else
	REQUIRE((value ? ::setenv(name, value, 1) : ::unsetenv(name)) == 0);
#endif
}

} // namespace

TEST_SUITE("stop at dead") {

	TEST_CASE("a failed parse of a pointer input stops early") {
		loaded l(items_grammar);
		size_t decoded = 0;
		parser<char>::options o;
		o.codec.decode = [&decoded](parser<char>::input& in)
			-> vector<char>
		{
			if (in.eof()) return {};
			const char ch = in.cur();
			in.next();
			++decoded;
			return { ch };
		};
		parser<char> p(l.g, o);
		const string in = error_at_10(megabyte);
		for (bool lr0 : { true, false }) {
			CAPTURE(lr0);
			decoded = 0;
			auto on = p.parse(in.data(), in.size(), opts(true, lr0));
			CHECK_FALSE(on.found);
			CHECK(on.parse_error.loc == 10);
			CHECK(decoded < 64);
			decoded = 0;
			auto off = p.parse(in.data(), in.size(), opts(false, lr0));
			CHECK_FALSE(off.found);
			CHECK(decoded == in.size());
		}
	}

	TEST_CASE("a failed parse of a stream reads no more bytes after the stop")
	{
		loaded l(items_grammar);
		parser<char> p(l.g);
		const string in = error_at_10(megabyte);
		counting_buf on_buf(in), off_buf(in);
		istream on_is(&on_buf), off_is(&off_buf);
		auto on = p.parse(on_is, opts(true));
		const error_view on_error = view(on);
		auto off = p.parse(off_is, opts(false));
		CHECK_FALSE(on.found);
		CHECK(on_buf.pos <= 11 + 4);
		CHECK(off_buf.pos == in.size());
		CHECK(on_error == view(off));
	}

	TEST_CASE("the error is the same at each level") {
		loaded l(items_grammar);
		parser<char> p(l.g);
		const vector<string> inputs = {
			error_at_10(megabyte),
			"aaaaz",
			"aab",
			"aaab" + string(20, 'a'),
			"aa\xF0\x9F\x98\x80" "aaaa",
			"aa\xF0\x9F",
			"aa\naa\nab" + string(100, 'a'),
			"aa\n\xC3\xA9" "aaaa",
		};
		for (const string& in : inputs)
		for (bool lr0 : { true, false })
		for (bool fs : { true, false }) {
			const string head = in.substr(0, 32);
			CAPTURE(head);
			CAPTURE(lr0);
			CAPTURE(fs);
			auto on = p.parse(in.data(), in.size(), opts(true, lr0, fs));
			const error_view on_error = view(on);
			// a failed result keeps its root, so a caller reads a forest
			CHECK(on.get_forest() != nullptr);
			auto off = p.parse(in.data(), in.size(), opts(false, lr0, fs));
			const error_view off_error = view(off);
			CHECK_FALSE(on_error.found);
			CHECK(on_error == off_error);
		}
	}

	TEST_CASE("the replay of a rejected input reads on past the stop") {
		// the LR(0) recognizer rewinds the input after a reject, so the
		// replay reads the input itself up to its own dead position
		loaded l("start => w (' ' w)*.\n"
			"w => 'a'+ | 'b' 'c'.\n");
		parser<char> p(l.g);
		const string in = "aaa aaa aab " + string(1000, 'a');
		for (bool lr0 : { true, false }) {
			CAPTURE(lr0);
			auto on = p.parse(in.data(), in.size(), opts(true, lr0));
			const error_view on_error = view(on);
			auto off = p.parse(in.data(), in.size(), opts(false, lr0));
			CHECK_FALSE(on_error.found);
			CHECK(on_error.loc == 10);
			CHECK(on_error == view(off));
		}
	}

	TEST_CASE("a successful parse does not change") {
		const vector<pair<string, string>> cases = {
			{ "start => k1 | k2.\n"
				"k1 => \"const\" >'a' 'a'.\n"
				"k2 => \"var\" 'x'.\n", "consta" },
			{ "start => xs & ~\"ab\".\n"
				"xs => (\"a\" | \"b\" | \"x\")+.\n", "abx" },
			{ "start => \"a\" e \"b\".\n"
				"e => !>'c'.\n", "ab" },
			{ "start => 'a' e 'b'.\n"
				"e => 'x'*.\n", "ab" },
			{ "start => w ' ' w.\n"
				"w => 'a'+ 'b'*.\n", "aaaaaaaabbb aab" },
			// after position 1 the only live items are parked conjuncts. The
			// grammar merges equal conjuncts, and it makes a rule of one
			// character a class, so the conjuncts differ and are two long.
			{ "start => s 'b'.\n"
				"s => 'a' 'a' & y 'a'.\n"
				"y => 'a'.\n", "aab" },
		};
		// a DFA scan of a regular rule hides the items of the item engine
		for (const auto& [src, in] : cases)
		for (bool lr0 : { true, false })
		for (bool scan : { true, false }) {
			CAPTURE(src);
			CAPTURE(lr0);
			CAPTURE(scan);
			loaded l(src);
			parser<char> p(l.g);
			auto on_opts = opts(true, lr0), off_opts = opts(false, lr0);
			on_opts.regular_scan = off_opts.regular_scan = scan;
			auto on = p.parse(in.data(), in.size(), on_opts);
			REQUIRE(on.found);
			const string on_tree = parser<char>::tree::get(
				on.get_bintree()).print_to_str();
			const bool on_amb = on.is_ambiguous();
			auto off = p.parse(in.data(), in.size(), off_opts);
			REQUIRE(off.found);
			CHECK(on_tree == parser<char>::tree::get(
				off.get_bintree()).print_to_str());
			CHECK(on_amb == off.is_ambiguous());
		}
	}

	TEST_CASE("a regular scan with a far end keeps the chart alive") {
		loaded l("start => w ' ' w.\n"
			"w => 'a'+ 'b'*.\n");
		parser<char> p(l.g);
		const string in = string(100, 'a') + " " + string(50, 'a') + "bb";
		auto r = p.parse(in.data(), in.size(), opts(true, false));
		CHECK(r.found);
		CHECK(p.regular_scans(l.g.nt("w").n()));
	}

	TEST_CASE("a dynamic grow does not change") {
		for (bool stop : { true, false }) {
			CAPTURE(stop);
			nonterminals<char> nts;
			prods<char> ps, start(nts("start")), def(nts("def")),
				chars(nts("chars")), alpha(nts("alpha")),
				tail(nts("tail"));
			char_class_fns<char> cc = predefined_char_classes<char>(
				{ "alpha" }, nts);
			ps(start, def + " " + tail);
			ps(def, prods<char>("t ") + chars + "=" + "X");
			ps(chars, alpha);
			ps(chars, chars + alpha);
			ps(tail, prods<char>("Y"));
			grammar<char> g(nts, ps, start, cc);
			const lit<char> type_name = g.nt("type_name");
			parser<char>::options popt;
			popt.dynamic_grow_nts = { { g.nt("def").n(),
				g.nt("chars").n() } };
			popt.on_dynamic_grow = [&](parser<char>::input& in, size_t,
				size_t from, size_t to)
			{
				g.add_dynamic_production_from(type_name,
					in.get_terminals(from, to));
			};
			parser<char> p(g, popt);
			parser<char>::parse_options probe = opts(stop);
			probe.start = type_name.n();
			const string bad = "t Point=X Z" + string(100, 'Y');
			CHECK_FALSE(p.parse(bad.data(), bad.size(), opts(stop)).found);
			CHECK_FALSE(p.parse("Point", 5, probe).found);
			const string good = "t Point=X Y";
			CHECK(p.parse(good.data(), good.size(), opts(stop)).found);
			CHECK(p.parse("Point", 5, probe).found);
		}
	}

	TEST_CASE("a start with only negated conjuncts reads the whole input") {
		loaded l("start => ~\"ab\".\n");
		CHECK(l.g.start_has_negation_only(l.g.start_literal()));
		parser<char> p(l.g);
		const string in = "xyz" + string(100000, 'x');
		auto r = p.parse(in.data(), in.size(), opts(true, false));
		CHECK(r.found);
		CHECK_FALSE(p.parse("ab", 2, opts(true, false)).found);
		loaded positive("start => xs & ~\"ab\".\n"
			"xs => (\"a\" | \"b\" | \"x\")+.\n");
		CHECK_FALSE(positive.g.start_has_negation_only(
			positive.g.start_literal()));
	}

#ifdef TAU_PARSER_MEASURE_COUNTERS
	TEST_CASE("the counters of a stopped parse") {
		loaded l(items_grammar);
		parser<char> p(l.g);
		const string in = error_at_10(1000);
		for (bool lr0 : { true, false })
		for (bool stop : { true, false }) {
			CAPTURE(lr0);
			CAPTURE(stop);
			auto o = opts(stop, lr0);
			o.measure_counters = true;
			auto r = p.parse(in.data(), in.size(), o);
			REQUIRE_FALSE(r.found);
			CHECK(counter(r.report(), "input length") == in.size());
			const size_t positions = counter(r.report(), "position count");
			if (stop) CHECK((positions != 0 && positions < in.size()));
			else CHECK(positions == in.size());
		}
		// a decoded input knows its count of terminals only after a read
		nonterminals<char, char32_t> nts;
		auto gr = tgf<char, char32_t>::from_string(nts,
			"start => item*.\n"
			"item => '\xC3\xA9' | 'b' 'c'.\n");
		REQUIRE(gr.has_value());
		grammar<char, char32_t> g(std::move(gr).value());
		parser<char, char32_t> u(g, default_parser_options<char, char32_t>());
		string text;
		for (size_t k = 0; k != 9; ++k) text += "\xC3\xA9";
		text += "b";
		for (size_t k = 0; k != 1000; ++k) text += "\xC3\xA9";
		for (bool lr0 : { true, false }) {
			CAPTURE(lr0);
			parser<char, char32_t>::parse_options o;
			o.stop_at_dead = true, o.lr0_states = lr0;
			o.measure_counters = true;
			auto r = u.parse(text.data(), text.size(), o);
			REQUIRE_FALSE(r.found);
			const size_t length = counter(r.report(), "input length");
			CHECK(length == counter(r.report(), "position count"));
			CHECK(length != 0);
			CHECK(length < text.size());
		}
		// a stream knows its length only after a read
		const string in_stream = error_at_10(1000);
		istringstream is(in_stream);
		auto o = opts(true);
		o.measure_counters = true;
		auto s = p.parse(is, o);
		REQUIRE_FALSE(s.found);
		const size_t length = counter(s.report(), "input length");
		CHECK(length == counter(s.report(), "position count"));
		CHECK(length != 0);
		CHECK(length < in_stream.size());
	}
#endif

	TEST_CASE("the variable TGF_STOP_AT_DEAD sets the default") {
		const char* old = std::getenv("TGF_STOP_AT_DEAD");
		const string saved = old ? old : "";
		const bool before = parse_defaults().stop_at_dead;
		set_env("TGF_STOP_AT_DEAD", "0");
		REQUIRE_FALSE(load_parse_defaults("TGF_").has_error());
		CHECK_FALSE(parse_defaults().stop_at_dead);
		CHECK_FALSE(parser<char>::parse_options{}.stop_at_dead);
		set_env("TGF_STOP_AT_DEAD", "1");
		REQUIRE_FALSE(load_parse_defaults("TGF_").has_error());
		CHECK(parse_defaults().stop_at_dead);
		set_env("TGF_STOP_AT_DEAD", old ? saved.c_str() : nullptr);
		parse_defaults().stop_at_dead = before;
	}
}
