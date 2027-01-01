// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The LR(0) automaton of Aycock and Horspool, and the recognizer with its
// states: it accepts the same inputs as the item engine, and the parse with
// the option gives the same tree.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "recoders.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <map>
#include <new>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "utility/diagnostics.h"
#include "tsan_skip.h"

using namespace std;
using namespace idni;

using code = diagnostics::code;

namespace {

namespace lr0_alloc {

std::atomic<std::size_t> new_calls = 0;
std::atomic<std::size_t> new_bytes = 0;
std::atomic<bool> count_new = false;
std::atomic<std::size_t> fail_at = 0;
// the bytes in use since the scope started, and their peak
std::atomic<std::ptrdiff_t> live_bytes = 0, peak_bytes = 0;

struct allocation_scope {
	explicit allocation_scope(std::size_t nth) {
		new_calls = 0;
		new_bytes = 0;
		live_bytes = peak_bytes = 0;
		fail_at = nth;
		count_new = true;
	}
	~allocation_scope() {
		count_new = false;
		fail_at = 0;
	}
};

#ifndef IDNI_PARSER_TEST_THREAD_SANITIZER
std::ptrdiff_t usable_size([[maybe_unused]] void* p) noexcept {
#ifdef __GLIBC__
	return static_cast<std::ptrdiff_t>(malloc_usable_size(p));
#else
	return 0;
#endif
}

void* allocate(std::size_t n) noexcept {
	if (count_new && ++new_calls == fail_at) return nullptr;
	void* p = std::malloc(n ? n : 1);
	if (count_new && p) {
		new_bytes += n;
		const std::ptrdiff_t live = live_bytes += usable_size(p);
		for (std::ptrdiff_t peak = peak_bytes; live > peak
			&& !peak_bytes.compare_exchange_weak(peak, live); ) {}
	}
	return p;
}

void release(void* p) noexcept {
	if (count_new && p) live_bytes -= usable_size(p);
	std::free(p);
}
#endif // IDNI_PARSER_TEST_THREAD_SANITIZER

} // namespace lr0_alloc

} // namespace

#ifndef IDNI_PARSER_TEST_THREAD_SANITIZER
void* operator new(std::size_t n) {
	if (void* p = lr0_alloc::allocate(n)) return p;
	throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
	if (void* p = lr0_alloc::allocate(n)) return p;
	throw std::bad_alloc();
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
	return lr0_alloc::allocate(n);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
	return lr0_alloc::allocate(n);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void operator delete(void* p) noexcept { lr0_alloc::release(p); }
void operator delete(void* p, std::size_t) noexcept { lr0_alloc::release(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept {
	lr0_alloc::release(p);
}
void operator delete[](void* p) noexcept { lr0_alloc::release(p); }
void operator delete[](void* p, std::size_t) noexcept {
	lr0_alloc::release(p);
}
void operator delete[](void* p, const std::nothrow_t&) noexcept {
	lr0_alloc::release(p);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
#endif // IDNI_PARSER_TEST_THREAD_SANITIZER

namespace {

using automaton = lr0_automaton<char>;
using kind = automaton::kind;

grammar<char> load(nonterminals<char>& nts, const string& src) {
	auto gr = tgf<char>::from_string(nts, src);
	ostringstream rep;
	gr.report().print(rep);
	INFO(rep.str());
	REQUIRE(gr.has_value());
	return std::move(gr).value();
}

vector<string> sorted(vector<string> v) {
	sort(v.begin(), v.end());
	return v;
}

vector<string> items_of(const automaton& a, uint32_t s) {
	REQUIRE(s != automaton::none);
	return sorted(a.state_text(s));
}

vector<string> done_of(grammar<char>& g, const automaton& a, uint32_t s) {
	vector<string> r;
	for (uint32_t h : a[s].done) r.push_back(g.nt(h).to_std_string());
	return sorted(r);
}

// The value of a counter in the printed report of a parse.
size_t counter(const diagnostics::report& rep, const string& name) {
	ostringstream os;
	rep.print(os);
	const string text = os.str();
	smatch m;
	const regex re(name + R"re(:\s+(\d+))re");
	return regex_search(text, m, re) ? stoul(m[1]) : 0;
}

template <typename T = char>
string text(tref t) {
	return t ? parser<char, T>::tree::get(t).print_to_str() : string();
}

// The error of a parse and the first error of its report.
template <typename R>
string error_text(const R& r) {
	using info = typename remove_cvref_t<decltype(r.parse_error)>::info_lvl;
	return r.parse_error.to_str(info::INFO_DETAILED) + "\n"
		+ string(r.report().first_error_message());
}

struct tally {
	size_t inputs = 0, found = 0, failed = 0, bad = 0, runs = 0,
		fallback = 0, other_failures = 0, dead = 0;
	string first;
};

// Parses each input with the option off, on, and on in the check mode,
// with the regular scan on and off. It compares the accept, the tree, the
// error and the report.
template<typename Tt = char>
void compare(const string& src, const vector<string>& inputs, tally& t,
	const string& variant = "", bool first_sets = true)
{
	options_repository repo;
	options_scope scope(repo);
	nonterminals<char, Tt> nts;
	auto gr = tgf<char, Tt>::from_string(nts, src);
	ostringstream rep;
	gr.report().print(rep);
	INFO(rep.str());
	REQUIRE(gr.has_value());
	grammar<char, Tt> g(std::move(gr).value());
	if (!variant.empty()) REQUIRE_FALSE(g.set_variant(variant).has_error());
	REQUIRE(g.bind_options().has_value());
	typename parser<char, Tt>::options popt{};
	if constexpr (std::is_same_v<Tt, char32_t>)
		popt = default_parser_options<char, char32_t>();
	parser<char, Tt> p(g, popt);
	REQUIRE(p.bind_options().has_value());
	REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
	REQUIRE(repo.set("first-sets", option_value(first_sets)).has_value());
	for (const auto& in : inputs)
	for (bool scan : { true, false }) {
		++t.inputs;
		REQUIRE(repo.set("regular-scan", option_value(scan)).has_value());
		REQUIRE(repo.set("lr0-states", option_value(false)).has_value());
		// a tref of one parse is not valid after the next parse
		auto off = p.parse(in.data(), in.size());
		const string off_tree = text<Tt>(off.found ? off.get_bintree()
			: nullptr);
		const string off_error = error_text(off);
		REQUIRE(repo.set("lr0-states", option_value(true)).has_value());
		auto on = p.parse(in.data(), in.size());
		const string on_tree = text<Tt>(on.found ? on.get_bintree()
			: nullptr);
		const string on_error = error_text(on);
		const size_t runs = counter(on.report(), "lr0 runs");
		const size_t accepts = counter(on.report(), "lr0 accepts");
		REQUIRE(repo.set("lr0-check", option_value(true)).has_value());
		auto both = p.parse(in.data(), in.size());
		const string both_tree = text<Tt>(both.found ? both.get_bintree()
			: nullptr);
		REQUIRE(repo.set("lr0-check", option_value(false)).has_value());
		t.runs += runs, t.found += off.found, t.failed += !off.found;
		t.fallback += counter(on.report(), "lr0 fallback items");
		t.dead += counter(on.report(), "lr0 dead origins");
		// a rejected input takes its error from the replay, which counts
		// no group
		t.other_failures += off.found
			&& counter(on.report(), "conjunction failures")
				!= counter(off.report(), "conjunction failures");
		if ((off.found != on.found || off_tree != on_tree || runs != 1
			|| accepts != (off.found ? 1u : 0u) || on.has_error()
				!= off.has_error() || on_error != off_error
			|| both.found != off.found || both_tree != off_tree
			|| both.has_error() != off.has_error()) && !t.bad++)
		{
			ostringstream detail;
			detail << '"' << in << "\" in " << src.substr(0, 80)
				<< "\nscan " << scan << ", off found " << off.found
				<< ", on found " << on.found << ", check found "
				<< both.found << ", lr0 runs " << runs
				<< ", lr0 accepts " << accepts
				<< "\noff tree:\n" << off_tree << "\non tree:\n" << on_tree
				<< "\ncheck tree:\n" << both_tree
				<< "\noff error:\n" << off_error << "\non error:\n"
				<< on_error << "\n";
			on.report().print(detail);
			t.first = detail.str();
		}
	}
	REQUIRE(repo.set("lr0-states", option_value(false)).has_value());
	p.unbind_options();
	g.unbind_options();
}

void check(const tally& t) {
	ostringstream os;
	os << "inputs " << t.inputs << ", parsed " << t.found << ", failed "
		<< t.failed << ", lr0 runs "
		<< t.runs << ", fallback items " << t.fallback
		<< ", first difference " << t.first;
	MESSAGE(os.str());
	CHECK(t.bad == 0);
	CHECK(t.runs == t.inputs);
}

vector<string> words(const string& alphabet, size_t max_len) {
	vector<string> out{ "" };
	for (size_t b = 0, e = 1, len = 0; len < max_len; ++len) {
		for (size_t i = b; i != e; ++i)
			for (char c : alphabet) out.push_back(out[i] + c);
		b = e, e = out.size();
	}
	return out;
}

#ifdef PROJECT_SOURCE_DIR
string read_file(const string& rel) {
	ifstream f(string(PROJECT_SOURCE_DIR) + "/" + rel);
	stringstream ss;
	ss << f.rdbuf();
	return ss.str();
}

// The inputs of each row of a .tgf.test file: each text in quotes after
// the colon.
vector<string> test_inputs(const string& rel) {
	vector<string> out;
	istringstream lines(read_file(rel));
	const regex quoted(R"re("((?:[^"\\]|\\.)*)")re");
	for (string line; getline(lines, line); ) {
		const size_t colon = line.find(": \"");
		if (line.starts_with("#") || colon == string::npos) continue;
		const string rest = line.substr(colon);
		for (sregex_iterator it(rest.begin(), rest.end(), quoted), end;
			it != end; ++it)
		{
			string s;
			const string q = (*it)[1];
			for (size_t i = 0; i < q.size(); ++i) {
				if (q[i] != '\\' || i + 1 == q.size()) {
					s += q[i];
					continue;
				}
				const char c = q[++i];
				s += c == 'n' ? '\n' : c == 't' ? '\t'
					: c == 'r' ? '\r' : c;
			}
			out.push_back(s);
		}
	}
	return out;
}
#endif // PROJECT_SOURCE_DIR

} // namespace

TEST_SUITE("lr0 automaton") {

	TEST_CASE("the start state holds the closure and the nullable rule") {
		nonterminals<char> nts;
		grammar<char> g = load(nts, "start => a 'c'.\n"
			"a => 'x' a | b.\n"
			"b => null.\n");
		automaton a(g);
		const uint32_t s0 = a.start(g.nt("start").n());
		CHECK(items_of(a, s0) == sorted({
			"start => . a 'c'", "start => a . 'c'",
			"a => . 'x' a", "a => . b", "a => b .",
			"b => . null", "b => null ." }));
		CHECK(done_of(g, a, s0) == sorted({ "a", "b" }));
		// the closure is its own predicted part
		CHECK(a.predicted(s0) == automaton::none);
		vector<string> steps;
		for (const auto& y : a[s0].steps)
			steps.push_back(y.k == kind::null ? "null" : string(1, y.l.t()));
		CHECK(sorted(steps) == sorted({ "c", "x", "null" }));
		CHECK(a.size() == 1);
	}

	TEST_CASE("a transition keeps the kernel and splits the predictions") {
		nonterminals<char> nts;
		grammar<char> g = load(nts, "start => a 'c'.\n"
			"a => 'x' a | b.\n"
			"b => null.\n");
		automaton a(g);
		const uint32_t s0 = a.start(g.nt("start").n());
		// the item engine does not skip a nullable literal after a scan
		const uint32_t sx = a.go(s0, automaton::key_of(lit<char>('x')));
		CHECK(items_of(a, sx) == sorted({ "a => 'x' . a" }));
		CHECK(a[sx].done.empty());
		const uint32_t sxa = a.go(sx, automaton::key_of(g.nt("a")));
		CHECK(items_of(a, sxa) == sorted({ "a => 'x' a ." }));
		CHECK(done_of(g, a, sxa) == sorted({ "a" }));
		const uint32_t px = a.predicted(sx);
		CHECK(items_of(a, px) == sorted({ "a => . 'x' a", "a => . b",
			"a => b .", "b => . null", "b => null ." }));
		CHECK(a.predicted(px) == automaton::none);
		const uint32_t sa = a.go(s0, automaton::key_of(g.nt("a")));
		CHECK(items_of(a, sa) == sorted({ "start => a . 'c'" }));
		// the nullable rule lets 'c' step from the start state too
		const uint32_t sc = a.go(s0, automaton::key_of(lit<char>('c')));
		CHECK(items_of(a, sc) == sorted({ "start => a 'c' ." }));
		CHECK(a.go(sa, automaton::key_of(lit<char>('c'))) == sc);
		CHECK(a.go(sx, automaton::key_of(lit<char>('x')))
			== automaton::none);
		// the predicted part of 'x' a reaches the kernel of 'x' again
		CHECK(a.go(px, automaton::key_of(lit<char>('x'))) == sx);
		CHECK(a.size() == 6);
		CHECK(a.transitions() == 6);
		const size_t before = a.size();
		CHECK(a.go(s0, automaton::key_of(lit<char>('x'))) == sx);
		CHECK(a.size() == before);
	}

	TEST_CASE("the kinds of the literals") {
		nonterminals<char> nts;
		// two terminals keep a rule out of the derived classes
		grammar<char> g = load(nts, "@use char classes digit, eof.\n"
			"start => p q m n digit eof.\n"
			"p => 'a' 'a'.\n"
			"q => r & ~s.\n"
			"r => 'b' 'b'.\n"
			"s => 'c' 'c'.\n"
			"m => 'd' 'd' | r & ~s.\n"
			"n => !>'b' 'e' 'e'.\n");
		automaton a(g, [&g](size_t x) { return x == g.nt("r").n(); });
		CHECK(a.nt_kind(g.nt("p").n()) == kind::states);
		CHECK(a.nt_kind(g.nt("q").n()) == kind::items);
		CHECK(a.nt_kind(g.nt("m").n()) == kind::mixed);
		CHECK(a.nt_kind(g.nt("r").n()) == kind::scanned);
		CHECK(a.nt_kind(g.nt("digit").n()) == kind::char_class);
		CHECK(a.nt_kind(g.nt("eof").n()) == kind::eof);
		CHECK(a.kind_of(lit<char>('a')) == kind::terminal);
		const auto& n_prods = g.prod_ids_of_literal(g.nt("n"));
		REQUIRE(n_prods.size() == 1);
		CHECK(a.kind_of(g[*n_prods.begin()][0][0]) == kind::lookaround);
		// a state holds only the plain production of a mixed nonterminal
		CHECK(items_of(a, a.start(g.nt("m").n()))
			== sorted({ "m => . 'd' 'd'" }));
		const uint32_t s0 = a.start(g.nt("start").n());
		CHECK(items_of(a, s0) == sorted({ "start => . p q m n digit eof",
			"p => . 'a' 'a'" }));
	}
}

TEST_SUITE("lr0 states: the cases") {

	TEST_CASE("nullable literals and empty completions") {
		tally t;
		compare("start => a b a.\n"
			"a => 'x'? b.\n"
			"b => 'y'* | null.\n", words("xy", 4), t);
		check(t);
	}

	TEST_CASE("left and right recursion") {
		tally t;
		compare("start => l ';' r.\n"
			"l => l 'a' | 'a'.\n"
			"r => 'b' r | 'b'.\n", words("ab;", 5), t);
		check(t);
	}

	TEST_CASE("an ambiguous grammar") {
		tally t;
		compare("start => e.\n"
			"e => e '+' e | 'a'.\n", words("a+", 5), t);
		check(t);
	}

	TEST_CASE("a conjunction and a negation") {
		tally t;
		compare("@trim children w, kw.\n"
			"start => w & ~kw.\n"
			"w => 'a'+ 'b'*.\n"
			"kw => \"ab\".\n", words("ab", 4), t);
		compare("start => x & ~w.\n"
			"x => ('a' | 'b')+.\n"
			"w => 'a'+.\n", words("ab", 4), t);
		check(t);
		CHECK(t.fallback > 0);
	}

	TEST_CASE("a start with only negated conjuncts keeps the item engine "
		"alone")
	{
		// each verdict with the recognizer, in the check mode and with
		// the item engine alone, and the runs of the recognizer
		auto verdicts = [](const string& src, const vector<string>& inputs) {
			options_repository repo;
			options_scope scope(repo);
			nonterminals<char> nts;
			grammar<char> g = load(nts, src);
			REQUIRE(g.bind_options().has_value());
			parser<char> p(g);
			REQUIRE(p.bind_options().has_value());
			REQUIRE(repo.set("measure-counters", option_value(true))
				.has_value());
			string r;
			for (const auto& in : inputs) {
				REQUIRE(repo.set("lr0-states", option_value(true))
					.has_value());
				auto on = p.parse(in.data(), in.size());
				const size_t runs = counter(on.report(), "lr0 runs");
				REQUIRE(repo.set("lr0-check", option_value(true))
					.has_value());
				auto both = p.parse(in.data(), in.size());
				REQUIRE(repo.set("lr0-check", option_value(false))
					.has_value());
				REQUIRE(repo.set("lr0-states", option_value(false))
					.has_value());
				auto off = p.parse(in.data(), in.size());
				r += in + ":" + to_string(on.found) + to_string(both.found)
					+ to_string(off.found) + " runs " + to_string(runs)
					+ "\n";
			}
			p.unbind_options();
			g.unbind_options();
			return r;
		};
		CHECK(verdicts("start => ~\"ab\".\n", { "xyz", "abc", "ab", "" })
			== string("xyz:111 runs 0\nabc:111 runs 0\nab:000 runs 0\n"
				":111 runs 0\n"));
		CHECK(verdicts("start => ~\"ab\" | \"q\".\n", { "xyz", "ab", "q" })
			== string("xyz:111 runs 0\nab:000 runs 0\nq:111 runs 0\n"));
		// each negation fails the input that it matches
		CHECK(verdicts("start => ~\"ab\" & ~\"cd\".\n",
				{ "xy", "ab", "cd", "abc", "" })
			== string("xy:111 runs 0\nab:000 runs 0\ncd:000 runs 0\n"
				"abc:111 runs 0\n:111 runs 0\n"));
		CHECK(verdicts("start => a & ~\"aa\" & ~\"aaa\".\n"
				"a => 'a'+.\n", { "a", "aa", "aaa", "aaaa" })
			== string("a:111 runs 1\naa:000 runs 1\naaa:000 runs 1\n"
				"aaaa:111 runs 1\n"));
		tally t;
		compare("start => a & ~b.\n"
			"a => 'a'+.\n"
			"b => \"aa\".\n", words("ab", 3), t);
		compare("start => a & ~\"aa\" & ~\"aaa\".\n"
			"a => 'a'+.\n", words("ab", 4), t);
		check(t);
	}

	TEST_CASE("a mixed nonterminal") {
		tally t;
		compare("start => m (' ' m)*.\n"
			"m => 'c' | id & ~kw.\n"
			"id => ('a' | 'b' | 'c')+.\n"
			"kw => \"ab\" | 'c'.\n", words("abc ", 4), t);
		check(t);
	}

	TEST_CASE("a group starts only where the item engine predicts it") {
		tally t;
		// the first set of the prefix group holds only 'u', so the item
		// engine predicts it only before a 'u'
		compare("start => t (' ' t)*.\n"
			"t => (id & q) '\"' | id | (id & q) id.\n"
			"id => ('a' | 'b' | 'u')+.\n"
			"q => 'u'.\n", words("abu\" ", 4), t);
		check(t);
		CHECK(t.other_failures == 0);
	}

	TEST_CASE("a state with more than 32767 steps keeps each step index") {
		// one state steps over each of 33000 code point terminals
		vector<char32_t> cps;
		for (char32_t c = 0x3400; c <= 0x4DBF; ++c) cps.push_back(c);
		for (char32_t c = 0x4E00; c <= 0x9FFF; ++c) cps.push_back(c);
		for (char32_t c = 0xAC00; cps.size() != 33000; ++c) cps.push_back(c);
		ostringstream src;
		src << "start => x+.\nx => ";
		for (size_t i = 0; i != cps.size(); ++i)
			src << (i ? " | " : "") << "'\\U" << hex << setw(8)
				<< setfill('0') << uint32_t(cps[i]) << "'";
		src << ".\n";
		tally t;
		compare<char32_t>(src.str(), { to_std_string(cps[32995]),
			to_std_string(cps[100]) }, t);
		check(t);
		CHECK(t.found == t.inputs);
	}

	TEST_CASE("the waiters of a dead origin go") {
		tally t;
		// a line completes all rules that start inside it
		string text;
		for (size_t k = 0; k != 300; ++k) text += "ab aabb\n";
		compare("start => line*.\n"
			"line => w (' ' w)* '\\n'.\n"
			"w => 'a' 'b' | 'a' w 'b'.\n", { text, "ab a\n" }, t);
		check(t);
		CHECK(t.dead > text.size());
	}

	TEST_CASE("a kept automaton gives the trees and the errors of a new one") {
		nonterminals<char> nts;
		grammar<char> g = load(nts, "start => line+.\n"
			"line => w (' ' w)* '\\n'.\n"
			"w => 'a' 'b' | 'a' w 'b'.\n"
			"w[g] => 'c'.\n"
			"w[h] => 'd' w.\n");
		g.productions_disable("g"), g.productions_disable("h");
		parser<char> kept(g);
		auto parse = [&g](parser<char>& p, const string& in, const char* s) {
			return p.parse(in.data(), in.size(), { .start = g.nt(s).n(),
				.measure_counters = true, .lr0_states = true });
		};
		// the new states of the kept parser
		auto same = [&](const string& in, const char* s) {
			auto k = parse(kept, in, s);
			const string kt = text(k.found ? k.get_bintree() : nullptr);
			const string ke = error_text(k);
			CHECK(counter(k.report(), "lr0 runs") == 1);
			parser<char> fresh(g);
			auto f = parse(fresh, in, s);
			INFO(in);
			CHECK(k.found == f.found);
			CHECK(kt == text(f.found ? f.get_bintree() : nullptr));
			CHECK(ke == error_text(f));
			return counter(k.report(), "lr0 new states");
		};
		CHECK(same("ab aabb\n", "start") > 0);
		CHECK(same("ab aabb\n", "start") == 0);
		CHECK(same("aabb", "w") > 0);
		CHECK(same("ab aabb\n", "start") == 0);
		CHECK(same("aabb", "w") == 0);
		same("aab ab\n", "start");
		same("c ab\n", "start");
		// a guard change drops the automata
		g.productions_enable("g");
		CHECK(same("c ab\n", "start") > 0);
		CHECK(same("acb", "w") > 0);
		g.productions_disable("g"), g.productions_enable("h");
		CHECK(same("dab ddab\n", "start") > 0);
		same("c ab\n", "start");
	}

	TEST_CASE("a guard set that comes back has its states again") {
		const string src = "start => line+.\n"
			"line => w (' ' w)* '\\n'.\n"
			"w => 'a' 'b' | 'a' w 'b'.\n"
			"w[g] => 'c'.\n"
			"w[h] => 'd' w.\n";
		const vector<set<string>> sets{ {}, { "g" }, { "h" }, { "g", "h" } };
		const vector<string> inputs{ "ab aabb\n", "acb c\n", "dab\n",
			"dc ab\n", "abb\n", "" };
		nonterminals<char> nts;
		grammar<char> g = load(nts, src);
		parser<char> p(g);
		auto parse = [](parser<char>& q, const string& in) {
			return q.parse(in.data(), in.size(),
				{ .measure_counters = true, .lr0_states = true });
		};
		vector<size_t> number(sets.size());
		// the second and the third round come back to each set
		for (size_t round = 0; round != 3; ++round)
			for (size_t i = 0; i != sets.size(); ++i) {
				g.set_enabled_productions(sets[i]);
				if (!round) number[i] = g.changes();
				CHECK(g.changes() == number[i]);
				CHECK(g.opt().enabled_guards == sets[i]);
				nonterminals<char> own_nts;
				grammar<char> own = load(own_nts, src);
				own.set_enabled_productions(sets[i]);
				for (const string& in : inputs) {
					parser<char> fresh(own);
					auto k = parse(p, in);
					const string kt = text(k.found ? k.get_bintree() : nullptr);
					const string ke = error_text(k);
					auto f = parse(fresh, in);
					INFO("round " << round << ", set " << i << ": " << in);
					CHECK(k.found == f.found);
					CHECK(kt == text(f.found ? f.get_bintree() : nullptr));
					CHECK(ke == error_text(f));
					if (round) CHECK(counter(k.report(),
						"lr0 new states") == 0);
				}
			}
		CHECK(set<size_t>(number.begin(), number.end()).size()
			== sets.size());
		// the same set again follows a change of the productions, so its
		// tables are made again
		g.set_enabled_productions(sets.back());
		CHECK(g.changes() > *max_element(number.begin(), number.end()));
		CHECK(counter(parse(p, inputs[0]).report(), "lr0 new states") > 0);
	}

	TEST_CASE("a name that is gone leaves the states from before it") {
		const string src = "@dynamic name; kind.\n"
			"start => line+.\n"
			"line => (name | kind | w) '\\n'.\n"
			"name => 'x'.\n"
			"kind => 'q'.\n"
			"w => 'a' 'b' | 'a' w 'b'.\n"
			"w[g] => 'c'.\n";
		const vector<set<string>> sets{ {}, { "g" } };
		const vector<string> inputs{ "ab\n", "zz\naabb\n", "acb\n", "y\n",
			"zz" };
		// the names, and the kinds: zz is one and then the other
		using names = pair<set<string>, set<string>>;
		const vector<names> declared{ {}, { { "zz" }, {} },
			{ {}, { "zz" } }, { { "y", "zz" }, {} } };
		// a parse takes the names of its context where a hook is set
		auto hooked = [](grammar<char>& of) {
			parser<char>::options o;
			o.dynamic_grow_nts = { { of.nt("line").n(), of.nt("name").n() } };
			o.on_dynamic_grow = [](parser<char>::input&, size_t, size_t,
				size_t) {};
			return o;
		};
		struct answer { bool found; string tree, error; size_t fresh; };
		auto ask = [](parser<char>& q, const string& in, const names& with) {
			grammar<char>& of = q.get_grammar();
			dynamic_context<char> ctx;
			ctx.values[of.nt("name").n()] = with.first;
			ctx.values[of.nt("kind").n()] = with.second;
			parser<char>::parse_options o;
			o.measure_counters = o.lr0_states = true, o.dynamic_ctx = &ctx;
			auto r = q.parse(in.data(), in.size(), o);
			return answer{ r.found, text(r.found ? r.get_bintree() : nullptr),
				error_text(r), counter(r.report(), "lr0 new states") };
		};
		nonterminals<char> nts;
		grammar<char> g = load(nts, src);
		parser<char> p(g, hooked(g));
		vector<size_t> number;
		string as_name, as_kind;
		for (size_t round = 0; round != 3; ++round)
			for (size_t i = 0; i != declared.size() * sets.size(); ++i) {
				const names& with = declared[i / sets.size()];
				g.set_enabled_productions(sets[i % sets.size()]);
				nonterminals<char> own_nts;
				grammar<char> own = load(own_nts, src);
				own.set_enabled_productions(sets[i % sets.size()]);
				for (const string& in : inputs) {
					parser<char> fresh(own, hooked(own));
					const answer k = ask(p, in, with), f = ask(fresh, in, with);
					INFO("round " << round << ", state " << i << ": " << in);
					CHECK(k.found == f.found);
					CHECK(k.tree == f.tree);
					CHECK(k.error == f.error);
					if (round) CHECK(k.fresh == 0);
					if (in != inputs[1]) continue;
					CHECK(k.found == (i >= sets.size()));
					if (i == 2) as_name = k.tree;
					if (i == 4) as_kind = k.tree;
				}
				if (!round) number.push_back(g.changes());
				CHECK(g.changes() == number[i]);
			}
		CHECK(set<size_t>(number.begin(), number.end()).size()
			== number.size());
		CHECK(as_name != as_kind);
		// more names at once than states are kept
		nonterminals<char> many_nts;
		grammar<char> many = load(many_nts, src);
		parser<char> q(many, hooked(many));
		names twenty;
		for (char c = 'a'; c != 'u'; ++c) twenty.first.insert(string(3, c));
		CHECK(ask(q, "ab\n", {}).fresh > 0);
		const size_t before = many.changes();
		CHECK(ask(q, "ttt\nab\n", twenty).found);
		CHECK(many.changes() != before);
		CHECK(ask(q, "ab\n", {}).fresh == 0);
		CHECK(many.changes() == before);
	}

	TEST_CASE("the recognizer reads first where a grow hook is set") {
		using spans = vector<pair<size_t, size_t>>;
		struct answer {
			bool found;
			string tree, error;
			spans hooked;
			size_t runs, accepts;
			bool declared;
		};
		// the regular scan reads the child in one go, and no scan reads it
		const string scanned = "chars => alpha | chars alpha.\n";
		const string nested = "chars => 'a' 'b' | 'a' chars 'b'.\n";
		auto ask = [](const string& child, const string& in, bool lr0) {
			nonterminals<char> nts;
			grammar<char> g = load(nts, "@use char classes alpha, digit.\n"
				"start => def | digit+.\n"
				"def => 't' ' ' chars '=' 'X'.\n" + child);
			const lit<char> name = g.nt("name");
			spans hooked;
			parser<char>::options o;
			o.dynamic_grow_nts = { { g.nt("def").n(), g.nt("chars").n() } };
			o.on_dynamic_grow = [&](parser<char>::input& input, size_t,
				size_t from, size_t to)
			{
				hooked.emplace_back(from, to);
				g.add_dynamic_production_from(name,
					input.get_terminals(from, to));
			};
			parser<char> p(g, o);
			auto r = p.parse(in.data(), in.size(),
				{ .measure_counters = true, .lr0_states = lr0 });
			answer a{ r.found, text(r.found ? r.get_bintree() : nullptr),
				error_text(r), hooked, counter(r.report(), "lr0 runs"),
				counter(r.report(), "lr0 accepts"), false };
			a.declared = p.parse("ab", 2, { .start = name.n(),
				.lr0_states = lr0 }).found;
			return a;
		};
		for (const string& child : { scanned, nested })
			for (const char* in : { "123", "t ab=X", "t aabb=X", "t ab=",
				"t ab=Y", "12x", "t 1=X", "" })
		{
			const answer on = ask(child, in, true),
				off = ask(child, in, false);
			INFO(child << in);
			CHECK(on.found == off.found);
			CHECK(on.tree == off.tree);
			CHECK(on.error == off.error);
			CHECK(on.hooked == off.hooked);
			CHECK(on.declared == off.declared);
			CHECK(on.runs == 1);
			CHECK(off.runs == 0);
		}
		// no child of the hook completes: the recognizer reads alone
		const answer number = ask(scanned, "123", true);
		CHECK(number.accepts == 1);
		CHECK(number.hooked.empty());
		// one completes: the item engine reads, with the hook
		for (const string& child : { scanned, nested }) {
			const answer def = ask(child, "t ab=X", true);
			CHECK(def.found);
			CHECK_FALSE(def.hooked.empty());
			CHECK(def.declared);
		}
	}

	TEST_CASE("a conjunct that completes another group at its origin") {
		tally t;
		compare("start => r.\n"
			"r => s & ~u.\n"
			"s => ('a' | 'b')* & ~v.\n"
			"v => 'b'+.\n"
			"u => 'a'.\n", words("ab", 4), t);
		check(t);
	}

	TEST_CASE("an empty group") {
		tally t;
		compare("start => 'a' e 'b'.\n"
			"e => x & ~y | 'c'.\n"
			"x => 'd'*.\n"
			"y => 'd'.\n", words("abcd", 4), t);
		check(t);
	}

	TEST_CASE("a lookahead and a lookbehind") {
		tally t;
		compare("start => w ('b' | 'c')?.\n"
			"w => 'a'+ !>'b'.\n", words("abc", 4), t);
		compare("start => 'b'? w.\n"
			"w => <!'b' 'a'+.\n", words("ab", 4), t);
		check(t);
	}

	TEST_CASE("the end of the input") {
		tally t;
		compare("@use char classes eof.\n"
			"start => w 'b'?.\n"
			"w => 'a'+ eof | 'a'.\n", words("ab", 4), t);
		check(t);
	}

	TEST_CASE("a nonterminal that accepts every continuation") {
		tally t;
		compare("@use char class any.\n"
			"start => x ' ' w | x.\n"
			"x => 'a'+.\n"
			"w => any* & ~'b'.\n", words("ab ", 4), t);
		check(t);
	}

	TEST_CASE("unbounded complements keep the Earley span context") {
		tally t;
		auto inputs = words("abc|", 4);
		inputs.push_back("a|bxx");
		inputs.push_back("a|bc");
		compare("@use char class any.\n"
			"start => x '|' w.\n"
			"x => 'a'.\n"
			"w => 'a' | 'b' nc.\n"
			"nc => any* & ~'c'.\n", inputs, t);
		check(t);
	}

	TEST_CASE("character classes and nested lists") {
		tally t;
		compare("@use char classes alpha, any.\n"
			"start => (id & ew) \"+\".\n"
			"id => alpha+.\n"
			"ew => any* alpha.\n", { "ab+", "if+", "a1+", "+" }, t);
		compare("@use char class digit, space.\n"
			"start => list.\n"
			"list => item (_ ',' _ item)*.\n"
			"item => digit+ | '(' _ list _ ')'.\n"
			"_ => space*.\n",
			{ "1", "1,2", "12 , (3, 4), 5", "((1))", "(1", "1,,2" }, t);
		check(t);
	}

	TEST_CASE("a free-head conjunct runs in the states") {
		const string any_run = "any_run => null | any_run any.\n",
			base = "@use char classes any, space.\n"
			"start => s | 'x' start.\nq => 'b' | 'a' 'b'.\n"
			"y => 'a' any & any 'b'.\n" + any_run;
		const string t = "t => 'a' t | 'b' t | 'a' | 'b'.\n";
		const string enum_head = "@use char classes any, alpha.\n"
			"start => enum_head_colon.\n"
			"enum_head_colon => (decl & ([any_run nonword_char] \"enum\" __ "
			"[nested_name_specifier _] identifier))\n"
			"\t_ (member_declarator_list & (':' !>':' any_run)).\n"
			"decl => dname | decl __ dname.\n"
			"dname => word | word \"::\" word.\n"
			"word => alpha | word alpha.\n"
			"identifier => word & ~\"enum\".\n"
			"nested_name_specifier => word \"::\".\n"
			"__ => ' ' | __ ' '.\n_ => __ | null.\n"
			"nonword_char => ' ' | ':' | ';' | '('.\n"
			"member_declarator_list => ':' word | member_declarator_list "
			"',' word.\n" + any_run;
		// the plain form, the optional form, and a P with a conjunction
		const vector<pair<string, vector<string>>> rows{
			{ base + "s => any_run & (any_run y).\n", words("abx", 5) },
			{ base + "s => any_run & any_run q.\n", words("ab x", 4) },
			{ "@use char classes any.\nstart => any_run & (any_run y).\n"
				"y => 'a' any & any 'b'.\n" + any_run, words("abx", 5) },
			{ base + "s => any_run & ([any_run ' '] q).\n", words("ab x", 4) },
			{ base + "s => any_run & ([any_run ' '] y).\n", words("ab x", 4) },
			{ base + "s => any_run & ([any_run space] q).\n",
				words("ab x", 4) },
			{ "@use char classes any.\nstart => 'x' s | 'z' u.\n"
				"q => 'b' | 'a' 'b'.\ns => any_run & (any_run q).\n"
				"u => any_run & ([any_run ' '] q).\n" + any_run,
				words("abxz ", 4) },
			{ "@use char classes any.\nstart => 'x' s ';' | 'z'.\n"
				"s => t & (any_run y).\ny => 'a' any & any 'b'.\n" + t
				+ any_run, words("abxz;q", 4) },
			{ enum_head, { "enum a :b", "x enum a:b", "xenum a:b",
				"enum c::a :b", "x(enum a :b", "enum enum :b", "enum a",
				"x enum" } } };
		for (const auto& [src, in] : rows) {
			INFO(src);
			{
				options_repository repo;
				options_scope scope(repo);
				nonterminals<char> nts;
				grammar<char> g = load(nts, src);
				REQUIRE(g.bind_options().has_value());
				CHECK(!g.suffix_tests().empty());
				g.unbind_options();
			}
			tally c;
			compare(src, in, c);
			check(c);
		}
	}

	TEST_CASE("a free-head conjunct of a char32_t grammar runs in the states") {
		const string base = "@use char classes any, space.\n"
			"start => s | 'x' start.\nq => 'b' | 'a' 'b'.\n"
			"any_run => null | any_run any.\n";
		vector<string> in = words("ab x", 3);
		for (const char* s : { "\xc3\xa9" "b", "a\xc3\xa9" " b",
			"\xff" "b", "a\xff" "b", "b\xff", "\xff" " b", "x\xff" "ab",
			"\xe2\x82" "ab", "x \xf0\x9f\x98\x80 ab" }) in.push_back(s);
		for (const string& src : { base + "s => any_run & (any_run q).\n",
			base + "s => any_run & ([any_run ' '] q).\n" })
		{
			INFO(src);
			{
				options_repository repo;
				options_scope scope(repo);
				nonterminals<char, char32_t> nts;
				auto gr = tgf<char, char32_t>::from_string(nts, src);
				REQUIRE(gr.has_value());
				grammar<char, char32_t> g(std::move(gr).value());
				REQUIRE(g.bind_options().has_value());
				CHECK(!g.suffix_tests().empty());
				g.unbind_options();
			}
			tally c;
			compare<char32_t>(src, in, c);
			check(c);
		}
	}

	TEST_CASE("a scanned nonterminal inside another") {
		tally t;
		compare("start => x (' ' x)*.\n"
			"x => w ('-' w)?.\n"
			"w => 'a'+ !>'b' | 'b'.\n", words("ab -", 4), t);
		check(t);
	}

	TEST_CASE("a rejected input gives the error of the item engine") {
		tally t;
		const string list = "@use char class digit.\n"
			"start => item (',' item)*.\n"
			"item => digit+ | '(' start ')'.\n";
		const vector<string> bad{ "", ",", "1,", "1,,2", "(1", "12)",
			"(1,(2)", "a" };
		compare(list, bad, t);
		// without the first sets and the scan, the parse has no replay
		compare(list, bad, t, "", false);
		// a cycle of negations on one span
		compare("start => a | 'q'.\na => d & ~b.\nb => d & ~a.\n"
			"d => \"x\".\n", { "x", "q", "y" }, t);
		// a conjunction that cannot start here still reaches the cycle of a
		compare("start => d.\na => 'y' & ~(a) & ~('x').\n"
			"d => a & 'x' a.\n", { "y", "x", "yx" }, t);
		check(t);
		CHECK(t.failed > 0);
	}

	TEST_CASE("a stream, binarize and the forest path keep the item engine "
		"alone")
	{
		options_repository repo;
		options_scope scope(repo);
		nonterminals<char> nts;
		grammar<char> g = load(nts, "start => 'a'+.\n");
		REQUIRE(g.bind_options().has_value());
		parser<char> p(g);
		REQUIRE(p.bind_options().has_value());
		REQUIRE(repo.set("measure-counters", option_value(true)).has_value());
		REQUIRE(repo.set("lr0-states", option_value(true)).has_value());
		auto ptr = p.parse("aaa", 3);
		CHECK(ptr.found);
		CHECK(counter(ptr.report(), "lr0 runs") == 1);
		istringstream input("aaa");
		auto stream = p.parse(input);
		CHECK(stream.found);
		CHECK(counter(stream.report(), "lr0 runs") == 0);
		parser<char>::options bo;
		bo.binarize = true;
		parser<char> bp(g, bo);
		auto bin = bp.parse("aaa", 3, { .measure_counters = true,
			.lr0_states = true });
		CHECK(bin.found);
		CHECK(counter(bin.report(), "lr0 runs") == 0);
		REQUIRE(repo.set("tree-path", option_value(string("forest")))
			.has_value());
		auto forest = p.parse("aaa", 3);
		CHECK(forest.found);
		CHECK(counter(forest.report(), "lr0 runs") == 0);
		p.unbind_options();
		g.unbind_options();
	}
}

namespace {

const char* words_src =
	"@use char classes alpha.\n"
	"start => stmt ('.' stmt)*.\n"
	"stmt => word.\n"
	"word => alpha+.\n";
const string words_input = "ex.ab.cd.exa.b.a.ex.b.ex.ab.cd.exa.b.a.ex.b";

// Fails each allocation of a parse in turn, until a parse needs no more.
void sweep(parser<char>& p, const string& in,
	const parser<char>::parse_options& po, const string& tree)
{
	for (std::size_t nth = 1; ; ++nth) {
		CAPTURE(nth);
		bool escaped = false;
		bool success = false;
		bool oom = false;
		std::size_t calls = 0;
		string got;
		try {
			lr0_alloc::allocation_scope allocations(nth);
			auto r = diagnostics::guarded<bool>([&] {
				diagnostics::result<bool> R;
				auto pr = p.parse(in.data(), in.size(), po);
				R.append(std::move(pr.report()));
				if (!pr.found) return R;
				got = text(pr.get_bintree());
				return std::move(R).with_value(true);
			}, code::internal_error,
				diagnostics::code_name(code::internal_error));
			calls = lr0_alloc::new_calls;
			success = r.has_value();
			oom = r.report().first_error_code() == code::out_of_memory;
		} catch (const std::bad_alloc&) {
			escaped = true;
		}
		REQUIRE_FALSE(escaped);
		if (calls < nth) {
			REQUIRE(success);
			CHECK(got == tree);
			return;
		}
		REQUIRE_FALSE(success);
		REQUIRE(oom);
	}
}

void sweep_twice(const parser<char>::parse_options& po) {
	nonterminals<char> nts;
	grammar<char> g = load(nts, words_src);
	parser<char> p(g);
	string tree;
	{
		auto r = p.parse(words_input.data(), words_input.size(), po);
		REQUIRE(r.found);
		tree = text(r.get_bintree());
	}
	sweep(p, words_input, po, tree);
	sweep(p, words_input, po, tree);
}

string all_levels(const parser<char>::result& r) {
	using error = parser<char>::error;
	string s;
	for (auto lv : { error::INFO_BASIC, error::INFO_DETAILED,
		error::INFO_ROOT_CAUSE })
		s += r.parse_error.to_str(lv) + "\n---\n";
	return s;
}

// Fails each allocation of a rejected parse in turn, until a parse needs no
// more, and runs `after` on the same parser after each failure.
template <typename F>
void sweep_reject(parser<char>& p, const string& in,
	const parser<char>::parse_options& po, const string& want, F&& after)
{
	for (std::size_t nth = 1; ; ++nth) {
		CAPTURE(nth);
		bool escaped = false;
		bool oom = false;
		std::size_t calls = 0;
		string got;
		try {
			lr0_alloc::allocation_scope allocations(nth);
			auto r = diagnostics::guarded<bool>([&] {
				diagnostics::result<bool> R;
				auto pr = p.parse(in.data(), in.size(), po);
				R.append(std::move(pr.report()));
				if (!pr.found) got = all_levels(pr);
				return R;
			}, code::internal_error,
				diagnostics::code_name(code::internal_error));
			calls = lr0_alloc::new_calls;
			oom = r.report().first_error_code() == code::out_of_memory;
		} catch (const std::bad_alloc&) {
			escaped = true;
		}
		REQUIRE_FALSE(escaped);
		if (calls < nth) {
			CHECK_FALSE(oom);
			CHECK(got == want);
			return;
		}
		REQUIRE(oom);
		after();
	}
}

} // namespace

TEST_SUITE("lr0 states: allocation failure") {

TEST_CASE("each failed allocation gives out_of_memory and the next parse accepts"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	sweep_twice({ .lr0_states = true });
}

TEST_CASE("each failed allocation in a compaction gives out_of_memory"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	const parser<char>::parse_options po{ .regular_scan = false,
		.lr0_states = true, .lr0_compact_min = 16 };
	{
		nonterminals<char> nts;
		grammar<char> g = load(nts, words_src);
		parser<char> p(g);
		auto measured = po;
		measured.measure_counters = true;
		auto r = p.parse(words_input.data(), words_input.size(), measured);
		REQUIRE(r.found);
		REQUIRE(counter(r.report(), "lr0 compactions") > 0);
	}
	sweep_twice(po);
}

// Each pair of positions holds an e, so the replay from the window reads the
// waiters of each origin before it from the recognizer.
TEST_CASE("each failed allocation of a replay from the window gives out_of_memory"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	nonterminals<char> nts;
	grammar<char> g = load(nts,
		"start => e.\ne => e '|' e | e '&' e | 'a'.\n");
	parser<char> p(g);
	const string good = "a&a|a&a|a&a|a";
	const string bad = good + ')';
	const parser<char>::parse_options po{ .lr0_states = true };
	string want;
	{
		auto measured = po;
		measured.measure_counters = true;
		auto r = p.parse(bad.data(), bad.size(), measured);
		REQUIRE_FALSE(r.found);
		want = all_levels(r);
		const size_t positions = counter(r.report(),
			"error replay positions");
		CHECK(positions > 0);
		CHECK(positions < 5);
	}
	sweep_reject(p, bad, po, want, [&] {
		CHECK(all_levels(p.parse(bad.data(), bad.size(), po)) == want);
		CHECK(p.parse(good.data(), good.size(), po).found);
	});
}

// A conjunction keeps each end of a scan only in the window of a replay.
TEST_CASE("a failed allocation in a replay leaves no window for the next parse"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	nonterminals<char> nts;
	grammar<char> g = load(nts, "@use char classes alpha.\n"
		"start => stmt ('.' stmt)*.\nstmt => word & ~bad.\n"
		"bad => 'x' 'x'.\nword => alpha+.\n");
	parser<char> p(g);
	const string good = "ab.cd.ef", bad = "ab.cd.!";
	const parser<char>::parse_options po{ .measure_counters = true,
		.lr0_states = true };
	auto dropped = [&] {
		auto r = p.parse(good.data(), good.size(), po);
		REQUIRE(r.found);
		return counter(r.report(), "regular longest end dropped ends");
	};
	const size_t want_dropped = dropped();
	REQUIRE(want_dropped > 0);
	string want;
	{
		auto r = p.parse(bad.data(), bad.size(), po);
		REQUIRE_FALSE(r.found);
		want = all_levels(r);
		CHECK(counter(r.report(), "error replay positions") > 0);
	}
	sweep_reject(p, bad, po, want, [&] {
		CHECK(dropped() == want_dropped);
	});
}

#ifdef __GLIBC__
// Without the first sets and the scan, the item engine parses from 0 after
// a reject, so the recognizer must not stay beside its chart.
TEST_CASE("a reject with no replay frees the recognizer before the item engine"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	nonterminals<char> nts;
	grammar<char> g = load(nts, "start => e.\ne => e '|' e | 'a'.\n");
	string in = "a";
	for (size_t k = 0; k != 200; ++k) in += "|a";
	in += ')';
	auto peak = [&](bool lr0) {
		parser<char> p(g);
		lr0_alloc::allocation_scope count(0);
		auto r = p.parse(in.data(), in.size(), { .first_sets = false,
			.regular_scan = false, .lr0_states = lr0 });
		CHECK_FALSE(r.found);
		return static_cast<size_t>(lr0_alloc::peak_bytes.load());
	};
	const size_t item_engine = peak(false), both = peak(true);
	INFO("peak bytes: item engine " << item_engine << ", with lr0 " << both);
	CHECK(both * 10 < item_engine * 11);
}

// The bytes in use at the end of the recognition of a reject.
std::ptrdiff_t bytes_after_reject(grammar<char>& g, const string& in,
	parser<char>::parse_options po)
{
	parser<char> p(g);
	std::ptrdiff_t live = -1;
	po.lr0_states = true;
	// the first parse fills the caches of the grammar, which are no bytes
	// of a parse
	CHECK_FALSE(parser<char>(g).parse(in.data(), in.size(), po).found);
	po.on_recognition_end = [&live](const parser<char>&) {
		live = lr0_alloc::live_bytes; };
	lr0_alloc::allocation_scope count(0);
	auto r = p.parse(in.data(), in.size(), po);
	CHECK_FALSE(r.found);
	return live;
}

// Only a replay reads the recognizer of a reject. recognize_only never runs
// one, so it gives the bytes of a parse that keeps no recognizer.
TEST_CASE("a reject with no replay keeps no recognizer"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	const string rules = "e => e '|' e | 'a'.\n";
	string in = "a";
	for (size_t k = 0; k != 200; ++k) in += "|a";
	constexpr std::ptrdiff_t slack = 4096;
	SUBCASE("the error search is off") {
		nonterminals<char> nts;
		grammar<char> g = load(nts, "start => e.\n" + rules);
		const auto off = bytes_after_reject(g, in + ')',
			{ .find_error = false });
		const auto recognize = bytes_after_reject(g, in + ')',
			{ .recognize_only = true });
		CAPTURE(off);
		CAPTURE(recognize);
		CHECK(off < recognize + slack);
	}
	SUBCASE("a lookahead has no valid check") {
		nonterminals<char> nts;
		grammar<char> g = load(nts, "@use char class any.\n"
			"start => e 'q' !>bc any*.\nbc => 'b' 'c'.\n"
			"bc[g] => 'b' bc 'c'.\n" + rules);
		g.productions_enable("g");
		const auto failed = bytes_after_reject(g, in + "qbd", {});
		const auto recognize = bytes_after_reject(g, in + "qbd",
			{ .recognize_only = true });
		CAPTURE(failed);
		CAPTURE(recognize);
		CHECK(failed < recognize + slack);
	}
}
#endif

// The sweep of a parse reaches the print only at some failures, and a stream
// insert of the STL turns a failed allocation into a stream state.
TEST_CASE("each failed allocation of the tree print escapes"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	nonterminals<char> nts;
	grammar<char> g = load(nts, words_src);
	parser<char> p(g);
	auto r = p.parse(words_input.data(), words_input.size(),
		{ .lr0_states = true });
	REQUIRE(r.found);
	const tref t = r.get_bintree();
	const string tree = text(t);
	for (std::size_t nth = 1; ; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		bool escaped = false;
		std::size_t calls = 0;
		string got;
		try {
			lr0_alloc::allocation_scope allocations(nth);
			got = text(t);
			calls = lr0_alloc::new_calls;
		} catch (const std::bad_alloc&) {
			escaped = true;
		}
		if (escaped) continue;
		REQUIRE(calls < nth);
		CHECK(got == tree);
		return;
	}
}

}

#ifdef TAU_PARSER_MEASURE_COUNTERS
namespace {

// The counts in the scope @p scope of a report, by the name of the head.
map<string, size_t> by_head(const diagnostics::report& rep,
	const string& scope)
{
	map<string, size_t> r;
	const auto& ns = rep.nodes();
	for (size_t i = 0; i != ns.size(); ++i) {
		if (rep.str(ns[i].key) != scope) continue;
		for (const auto& c : ns)
			if (c.parent == static_cast<int32_t>(i))
				r[string(rep.str(c.key))] = static_cast<size_t>(c.value);
	}
	return r;
}

// `one` holds, `two` fails in the solver, and the negation of `three`
// fails it before the solver.
const string heads_src = "start => one | two | three.\n"
	"one => p & q.\n"
	"two => p & r.\n"
	"three => p & ~q.\n"
	"p => \"ab\".\n"
	"q => 'a' 'b'.\n"
	"r => \"bb\".\n";

} // namespace

TEST_SUITE("measure counters by head") {

TEST_CASE("the item engine counts the conjunctions of each head") {
	nonterminals<char> nts;
	grammar<char> g = load(nts, heads_src);
	parser<char> p(g);
	auto r = p.parse("ab", 2, { .measure_counters = true,
		.regular_scan = false, .lr0_states = false });
	REQUIRE(r.found);
	const auto attempts = by_head(r.report(), "conjunction attempts by head");
	const auto failures = by_head(r.report(), "conjunction failures by head");
	CHECK(attempts == map<string, size_t>{ { "one", 1 }, { "two", 1 } });
	CHECK(failures == map<string, size_t>{ { "two", 1 }, { "three", 1 } });
	CHECK(counter(r.report(), "conjunction attempts") == 1);
	CHECK(counter(r.report(), "conjunction failures") == 2);
	CHECK(by_head(r.report(), "lr0 fallback items by head").empty());
}

TEST_CASE("the recognizer counts its fallback items by head") {
	nonterminals<char> nts;
	grammar<char> g = load(nts, heads_src);
	parser<char> p(g);
	auto r = p.parse("ab", 2, { .measure_counters = true,
		.regular_scan = false, .lr0_states = true });
	REQUIRE(r.found);
	REQUIRE(counter(r.report(), "lr0 runs") == 1);
	const auto items = by_head(r.report(), "lr0 fallback items by head");
	size_t sum = 0;
	for (const auto& [head, n] : items) {
		CHECK((head == "one" || head == "two" || head == "three"));
		sum += n;
	}
	CHECK(items.size() == 3);
	CHECK(sum == counter(r.report(), "lr0 fallback items"));
	CHECK(by_head(r.report(), "conjunction failures by head")
		== map<string, size_t>{ { "two", 1 }, { "three", 1 } });
}

TEST_CASE("the report names the 20 heads with the largest counts") {
	string src = "start => h0";
	for (size_t i = 1; i != 25; ++i) src += " | h" + to_string(i);
	src += ".\np => \"ab\".\nq => 'a' 'b'.\n";
	for (size_t i = 0; i != 25; ++i)
		src += "h" + to_string(i) + " => p & q.\n";
	nonterminals<char> nts;
	grammar<char> g = load(nts, src);
	parser<char> p(g);
	auto r = p.parse("ab", 2, { .measure_counters = true,
		.regular_scan = false, .lr0_states = false });
	REQUIRE(r.found);
	const auto attempts = by_head(r.report(), "conjunction attempts by head");
	CHECK(attempts.size() == 20);
	for (const auto& [head, n] : attempts) CHECK(n == 1);
	// equal counts keep the heads with the lowest nonterminal index
	vector<pair<size_t, string>> by_index;
	for (size_t i = 0; i != 25; ++i) {
		const string h = "h" + to_string(i);
		by_index.emplace_back(g.nt(h).n(), h);
	}
	sort(by_index.begin(), by_index.end());
	map<string, size_t> lowest;
	for (size_t i = 0; i != 20; ++i) lowest[by_index[i].second] = 1;
	CHECK(attempts == lowest);
}

TEST_CASE("a parse with the counters off has no head node") {
	nonterminals<char> nts;
	grammar<char> g = load(nts, heads_src);
	parser<char> p(g);
	for (bool lr0 : { false, true }) {
		auto r = p.parse("ab", 2, { .regular_scan = false,
			.lr0_states = lr0 });
		REQUIRE(r.found);
		CHECK(by_head(r.report(), "conjunction attempts by head").empty());
		CHECK(by_head(r.report(), "conjunction failures by head").empty());
		CHECK(by_head(r.report(), "lr0 fallback items by head").empty());
	}
}

// No origin with waiters dies before the error, so the chart of a reject is
// largest there. Only the kept sets of the window can then move the peak,
// and they hold far less than 100 kb.
TEST_CASE("the chart peak of the recognizer is never below its chart") {
	nonterminals<char> nts;
	grammar<char> g = load(nts, "start => e.\ne => e '|' e | 'a'.\n");
	parser<char> p(g);
	string good = "a";
	for (size_t k = 0; k != 400; ++k) good += "|a";
	for (const bool accept : { false, true }) {
		CAPTURE(accept);
		const string in = accept ? good : good + ')';
		auto r = p.parse(in.data(), in.size(), { .measure_counters = true,
			.lr0_states = true });
		REQUIRE(r.found == accept);
		REQUIRE(counter(r.report(), "lr0 runs") == 1);
		const size_t chart = counter(r.report(), "lr0 chart kb");
		const size_t peak = counter(r.report(), "lr0 chart peak kb");
		CAPTURE(chart);
		CAPTURE(peak);
		CHECK(chart > 0);
		CHECK(peak >= chart);
		if (!accept) CHECK(peak < chart + 100);
	}
}

}
#endif // TAU_PARSER_MEASURE_COUNTERS

#ifdef PROJECT_SOURCE_DIR
TEST_SUITE("lr0 states: the grammar test files") {

	TEST_CASE("the recognizer accepts the same inputs as the item engine") {
		struct suite { string grammar, tests, variant; };
		const suite files[] = {
			{ "tests/fixtures/conj.tgf", "tests/conj.tgf.test", "" },
			{ "tests/fixtures/lookahead.tgf", "tests/lookahead.tgf.test", "" },
			{ "tests/fixtures/ambig_bc.tgf", "tests/ambig_bc.tgf.test", "" },
			{ "src/format/tgf.test/tgf.test.tgf", "tests/tgf.test.tgf.test",
				"" },
			{ "src/format/treemr/treemr.tgf",
				"src/format/treemr/treemr.tgf.test", "" },
			{ "src/format/json/json.tgf", "tests/format/json/json.tgf.test",
				"" },
			{ "src/format/json/json.tgf",
				"tests/format/json/json-nonfinite.tgf.test", "nonfinite" },
			{ "src/format/csv/csv.tgf", "tests/format/csv/csv.tgf.test", "" },
			{ "src/format/csv/csv.tgf", "tests/format/csv/csv-tab.tgf.test",
				"tab" },
			{ "src/format/csv/csv.tgf", "tests/format/csv/csv-lf.tgf.test",
				"lf" },
			{ "src/format/csv/csv.tgf",
				"tests/format/csv/csv-tab-lf.tgf.test", "tab_lf" },
			{ "src/format/csv/csv.tgf",
				"tests/format/csv/csv-header.tgf.test", "header" },
		};
		tally t;
		for (const auto& f : files) {
			const auto inputs = test_inputs(f.tests);
			CAPTURE(f.tests);
			CHECK(!inputs.empty());
			const string src = read_file(f.grammar);
			if (f.grammar == string("tests/fixtures/lookahead.tgf"))
				compare<char32_t>(src, inputs, t, f.variant);
			else
				compare<char>(src, inputs, t, f.variant);
		}
		// A range above a byte needs code point terminals.
		const auto ranges = test_inputs("tests/range.tgf.test");
		CHECK(!ranges.empty());
		compare<char32_t>(read_file("tests/fixtures/range.tgf"), ranges, t);
		check(t);
	}

	TEST_CASE("a long scanned span keeps no set for each of its positions"
		* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
		nonterminals<char> nts;
		grammar<char> g = load(nts, read_file("src/format/json/json.tgf"));
		parser<char> p(g);
		const parser<char>::parse_options po{ .recognize_only = true,
			.lr0_states = true };
		auto measured = po;
		measured.measure_counters = true;
		auto allocations = [&](size_t len) {
			const string in = "\"" + string(len, 'a') + "\"";
			{
				auto r = p.parse(in.data(), in.size(), measured);
				REQUIRE(r.found);
				REQUIRE(counter(r.report(), "lr0 runs") == 1);
			}
			lr0_alloc::allocation_scope count(0);
			REQUIRE(p.parse(in.data(), in.size(), po).found);
			return lr0_alloc::new_calls.load();
		};
		const size_t short_span = allocations(1000);
		const size_t long_span = allocations(100000);
		INFO("allocations: short span " << short_span << ", long span "
			<< long_span);
		CHECK(long_span < short_span + 1000);
	}

	// The build parses the span of a scanned string again for its children.
	TEST_CASE("the span parse of a long scanned string keeps no chart row "
		"for each of its positions"
		* doctest::skip(idni::testing::skip_under_thread_sanitizer))
	{
		nonterminals<char> nts;
		grammar<char> g = load(nts, read_file("src/format/json/json.tgf"));
		parser<char> p(g);
		shaping_options s;
		s.to_trim_children.insert(g.nt("str").n());
		const parser<char>::parse_options po{ .build_shaping = &s,
			.lr0_states = true };
		auto bytes = [&](size_t len) {
			const string in = "\"" + string(len, 'a') + "\"";
			auto measured = po;
			measured.measure_counters = true;
			auto r = p.parse(in.data(), in.size(), measured);
			REQUIRE(r.found);
			REQUIRE(counter(r.report(), "regular span parses") > 0);
			const string tree = text(r.get_bintree());
			auto off = po;
			off.lr0_states = false;
			auto e = p.parse(in.data(), in.size(), off);
			REQUIRE(e.found);
			CHECK(text(e.get_bintree()) == tree);
			lr0_alloc::allocation_scope count(0);
			REQUIRE(p.parse(in.data(), in.size(), po).found);
			return lr0_alloc::new_bytes.load();
		};
		const size_t short_span = bytes(1000);
		const size_t long_span = bytes(100000);
		CHECK(long_span < short_span + 99000 * 200);
	}

	TEST_CASE("the grammar of tgf parses its own grammar files") {
		tally t;
		compare(read_file("src/format/tgf/tgf.tgf"), {
			read_file("src/format/tgf/tgf.tgf"),
			read_file("src/format/json/json.tgf"),
			read_file("src/format/csv/csv.tgf"),
			read_file("tests/fixtures/conj.tgf") }, t);
		check(t);
	}
}
#endif // PROJECT_SOURCE_DIR
