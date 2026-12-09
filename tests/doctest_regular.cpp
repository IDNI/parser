// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/regular.h"

#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>

using namespace std;
using namespace idni::regular;

TEST_CASE("a universal state stops a bounded scan before the next read") {
	store<char> rs;
	auto& d = rs.automaton(rs.neg(rs.word("x")));
	bool universal = false;
	size_t reads = 0;
	vector<size_t> ends;
	const size_t steps = d.ends_from({}, [&](size_t k) -> optional<char> {
		++reads;
		return k < 3 ? optional<char>('a') : nullopt;
	}, [&](size_t k) { ends.push_back(k); }, &universal);
	CHECK(universal);
	CHECK(steps == 1);
	CHECK(reads == 1);
	CHECK(ends == vector<size_t>{ 0 });
	ends.clear();
	d.ends({}, string_view("aaa"), [&](size_t k) { ends.push_back(k); });
	CHECK(ends == vector<size_t>{ 0, 1, 2, 3 });
}

namespace {

template <typename C>
expr fresh_deriv(store<C>& rs, expr r, symbol prev, code c) {
	const node n = rs[r];
	switch (n.k) {
	case kind::empty: case kind::eps: case kind::ahead: case kind::behind:
		return rs.empty_set();
	case kind::set:
		return rs.set_of(n.set).contains(c) ? rs.epsilon() : rs.empty_set();
	case kind::cat: {
		const expr a = n.args[0], b = n.args[1];
		expr d = rs.cat(fresh_deriv(rs, a, prev, c), b);
		return rs.nullable(a, prev, c)
			? rs.alt({ d, fresh_deriv(rs, b, prev, c) }) : d;
	}
	case kind::star: return rs.cat(fresh_deriv(rs, n.args[0], prev, c), r);
	case kind::neg: return rs.neg(fresh_deriv(rs, n.args[0], prev, c));
	case kind::alt: case kind::conj: {
		vector<expr> ds;
		for (expr a : n.args) ds.push_back(fresh_deriv(rs, a, prev, c));
		return n.k == kind::alt ? rs.alt(std::move(ds)) : rs.conj(std::move(ds));
	}
	}
	return rs.empty_set();
}

template <typename C>
void check_deriv_memo(code high) {
	store<C> rs;
	const expr a = rs.chars('a', 'a'), b = rs.chars('b', 'b');
	const expr look = rs.alt({ rs.ahead(char_set::of('a')),
		rs.behind(char_set::at_edge()), rs.behind(char_set::of(high)) });
	const expr shared = rs.conj({ look, rs.neg(rs.ahead(char_set::of('b'))) });
	const expr prefix = rs.alt({ shared, rs.cat(a, rs.star(b)) });
	const expr root = rs.alt({ rs.seq({ prefix, prefix, a }),
		rs.cat(prefix, rs.neg(rs.cat(b, look))),
		rs.seq({ rs.ahead(char_set::at_edge()), b }),
		rs.seq({ rs.ahead(char_set::of(high)), rs.chars(high, high) }) });
	const size_t initial = rs.size();
	vector<expr> roots{ root };
	for (expr r = 0; r < initial; ++r) roots.push_back(r);
	for (symbol prev : { edge, symbol('a'), symbol('b'), symbol(high) })
		for (code c : { code('a'), code('b'), high }) {
			const size_t count = roots.size();
			for (size_t i = 0; i < count; ++i) {
				const expr r = roots[i];
				CAPTURE(prev);
				CAPTURE(c);
				CAPTURE(r);
				const expr actual = rs.deriv(r, prev, c);
				CHECK(actual == fresh_deriv(rs, r, prev, c));
				if (i == 0) roots.push_back(actual);
			}
		}
	CHECK(rs.size() > initial);
}

TEST_CASE("derivatives equal fresh nullable calls across contexts and new nodes") {
	check_deriv_memo<char>(0xe9);
	check_deriv_memo<char32_t>(0x1f600);
}

// [a-c] and [d-f] fall into one lookahead group, so a test of one class
// fills the other class
template <typename C>
expr grouped_looks(store<C>& rs, code high, bool back) {
	const expr word = rs.seq({ rs.chars('d', 'f'), rs.star(rs.chars('a', 'c')),
		rs.ahead(char_set::of('x').unite(char_set::at_edge())) });
	vector<expr> xs{ rs.cat(rs.chars('a', 'c'), rs.ahead(char_set::of('x'))),
		word, rs.chars('x', 'x'), rs.chars(high, high) };
	if (back) xs.push_back(rs.seq({ rs.behind(char_set::of('a')),
		rs.chars(high, high), rs.ahead(char_set::of(high)) }));
	return rs.star(rs.alt(std::move(xs)));
}

template <typename C>
void check_group_accepts(code high) {
	store<C> rs;
	const expr root = grouped_looks(rs, high, true);
	auto& d = rs.automaton(root);
	const vector<code> alphabet{ 'a', 'b', 'd', 'e', 'x', high, 'q' };
	mt19937 rng(11);
	for (int n = 0; n != 300; ++n) {
		basic_string<C> in;
		const size_t len = rng() % 7;
		for (size_t i = 0; i != len; ++i)
			in.push_back(static_cast<C>(alphabet[rng() % alphabet.size()]));
		for (size_t start = 0; start <= in.size(); ++start) {
			set<size_t> direct;
			expr r = root;
			symbol prev = start ? store<C>::to_code(in[start - 1]) : edge;
			for (size_t e = start; ; ++e) {
				const symbol next = e < in.size() ? store<C>::to_code(in[e]) : edge;
				if (rs.nullable(r, prev, next)) direct.insert(e);
				if (e == in.size()) break;
				r = rs.deriv(r, prev, store<C>::to_code(in[e]));
				prev = next;
			}
			set<size_t> ends;
			d.ends(basic_string_view<C>(in), start,
				[&](size_t e) { ends.insert(e); });
			CAPTURE(n);
			CAPTURE(start);
			CHECK(ends == direct);
		}
	}
}

TEST_CASE("accept tests of a lookahead group equal direct nullable calls") {
	check_group_accepts<char>(0xe9);
	check_group_accepts<char32_t>(0x1f600);
}

TEST_CASE("a lookahead group keeps the steps of continuations") {
	store<char> rs;
	const expr root = grouped_looks(rs, 0xe9, false);
	// the classes of continuations: one byte for each group of the sets
	vector<uint32_t> sets, behind;
	rs.sets_of(root, sets, behind);
	std::map<vector<bool>, code> sig;
	vector<code> reps;
	for (code c = 0; c != 256; ++c) {
		vector<bool> key;
		for (auto id : sets) key.push_back(rs.set_of(id).contains(c));
		if (sig.try_emplace(std::move(key), c).second) reps.push_back(c);
	}
	// each live state takes one step for each class, and one accept test
	// for each class that does not step to the dead state
	size_t expected = 0, transitions = 0;
	std::set<expr> seen{ root };
	vector<expr> todo{ root };
	while (!todo.empty()) {
		const expr r = todo.back();
		todo.pop_back();
		if (r == rs.empty_set()) continue;
		for (code c : reps) {
			const expr t = rs.deriv(r, edge, c);
			++expected, ++transitions;
			if (t == rs.empty_set()) continue;
			++expected;
			if (seen.insert(t).second) todo.push_back(t);
		}
	}
	auto& d = rs.automaton(root);
	size_t steps = 1 << 16;
	REQUIRE(d.continuations(steps));
	CHECK((1 << 16) - steps == expected);
	CHECK(d.derivs() == transitions);
}

// An expression tree of the test, apart from the store, so that the naive
// matcher also checks the similarity rules of the store.
struct rx;
using rxp = shared_ptr<const rx>;
struct rx {
	enum op { none, eps, set, cat, alt, conj, neg, star, ahead, behind } o;
	char_set s;
	vector<rxp> a;
};

rxp mk(rx::op o, vector<rxp> a = {}) { return make_shared<rx>(rx{ o, {}, std::move(a) }); }
rxp mk(rx::op o, char_set s) { return make_shared<rx>(rx{ o, std::move(s), {} }); }
rxp chr(code c) { return mk(rx::set, char_set::of(c)); }
rxp rng(code lo, code hi) { return mk(rx::set, char_set::range(lo, hi)); }
rxp lit(const string& w) {
	vector<rxp> a;
	for (char c : w) a.push_back(chr(static_cast<unsigned char>(c)));
	return mk(rx::cat, std::move(a));
}

template <typename C>
expr build(store<C>& rs, const rxp& r) {
	vector<expr> xs;
	for (auto& x : r->a) xs.push_back(build(rs, x));
	switch (r->o) {
	case rx::none: return rs.empty_set();
	case rx::eps: return rs.epsilon();
	case rx::set: return rs.set(r->s);
	case rx::cat: return rs.seq(xs);
	case rx::alt: return rs.alt(xs);
	case rx::conj: return rs.conj(xs);
	case rx::neg: return rs.neg(xs[0]);
	case rx::star: return rs.star(xs[0]);
	case rx::ahead: return rs.ahead(r->s);
	case rx::behind: return rs.behind(r->s);
	}
	return rs.empty_set();
}

// The end positions of all matches of r in `in` from i, by backtracking.
template <typename C>
set<size_t> naive(const rxp& r, const basic_string<C>& in, size_t i) {
	auto sym = [&](size_t k) -> symbol {
		return k < in.size() ? store<C>::to_code(in[k]) : edge;
	};
	set<size_t> out;
	switch (r->o) {
	case rx::none: break;
	case rx::eps: out.insert(i); break;
	case rx::set:
		if (i < in.size() && r->s.contains(sym(i))) out.insert(i + 1);
		break;
	case rx::ahead: if (r->s.contains(sym(i))) out.insert(i); break;
	case rx::behind:
		if (r->s.contains(i ? sym(i - 1) : edge)) out.insert(i);
		break;
	case rx::cat: {
		set<size_t> cur{ i };
		for (auto& x : r->a) {
			set<size_t> nxt;
			for (size_t k : cur) for (size_t e : naive(x, in, k)) nxt.insert(e);
			cur = std::move(nxt);
		}
		out = cur;
		break;
	}
	case rx::alt:
		for (auto& x : r->a) for (size_t e : naive(x, in, i)) out.insert(e);
		break;
	case rx::conj:
		for (size_t e = i; e <= in.size(); ++e) out.insert(e);
		for (auto& x : r->a) {
			set<size_t> m = naive(x, in, i), keep;
			for (size_t e : out) if (m.count(e)) keep.insert(e);
			out = std::move(keep);
		}
		break;
	case rx::neg: {
		set<size_t> m = naive(r->a[0], in, i);
		for (size_t e = i; e <= in.size(); ++e) if (!m.count(e)) out.insert(e);
		break;
	}
	case rx::star: {
		out.insert(i);
		vector<size_t> todo{ i };
		while (!todo.empty()) {
			size_t k = todo.back();
			todo.pop_back();
			for (size_t e : naive(r->a[0], in, k))
				if (out.insert(e).second) todo.push_back(e);
		}
		break;
	}
	}
	return out;
}

template <typename C>
set<size_t> dfa_ends(store<C>& rs, expr e, const basic_string<C>& in, size_t i) {
	set<size_t> out;
	rs.automaton(e).ends(basic_string_view<C>(in), i,
		[&](size_t k) { out.insert(k); });
	return out;
}

string show(const rxp& r) {
	static const char* names[] = { "none", "eps", "set", "cat", "alt",
		"conj", "neg", "star", "ahead", "behind" };
	ostringstream os;
	os << "(" << names[r->o];
	if (r->o == rx::set || r->o == rx::ahead || r->o == rx::behind) {
		for (auto& [lo, hi] : r->s.ranges) os << " " << hex << lo << "-" << hi;
		if (r->s.edge) os << " edge";
	}
	for (auto& x : r->a) os << " " << show(x);
	os << ")";
	return os.str();
}

template <typename C>
struct generator {
	mt19937 rnd;
	vector<code> pool;   // the characters of the sets
	vector<code> input;  // the characters of the inputs

	size_t pick(size_t n) { return rnd() % n; }

	char_set any_set(bool with_edge) {
		char_set s;
		for (size_t k = 1 + pick(3); k-- > 0; ) {
			code a = pool[pick(pool.size())], b = pool[pick(pool.size())];
			if (pick(2)) b = a;
			s.add(min(a, b), max(a, b));
		}
		if (pick(5) == 0) s = s.complement(store<C>::max_code);
		s.edge = with_edge && pick(2);
		return s;
	}

	rxp any(int depth) {
		if (depth == 0 || pick(4) == 0) {
			switch (pick(10)) {
			case 0: return mk(rx::eps);
			case 1: return mk(rx::ahead, any_set(true));
			case 2: return mk(rx::behind, any_set(true));
			case 3: if (pick(3) == 0) return mk(rx::none); [[fallthrough]];
			default: return mk(rx::set, any_set(false));
			}
		}
		switch (pick(6)) {
		case 0: case 1: return mk(rx::cat, { any(depth - 1), any(depth - 1) });
		case 2: return mk(rx::alt, { any(depth - 1), any(depth - 1) });
		case 3: return mk(rx::conj, { any(depth - 1), any(depth - 1) });
		case 4: return mk(rx::neg, { any(depth - 1) });
		default: return mk(rx::star, { any(depth - 1) });
		}
	}

	vector<basic_string<C>> inputs(size_t max_len) {
		vector<basic_string<C>> out{ {} };
		for (size_t b = 0, e = 1, len = 0; len < max_len; ++len) {
			for (size_t i = b; i != e; ++i)
				for (code c : input)
					out.push_back(out[i] + static_cast<C>(c));
			b = e, e = out.size();
		}
		return out;
	}
};

// Compares the DFA with the naive matcher at each start of each input.
template <typename C>
void compare(generator<C>& g, size_t exprs, int depth, size_t max_len) {
	store<C> rs;
	auto ins = g.inputs(max_len);
	// a live expression has a match at some start and no match at another
	size_t checks = 0, bad = 0, live = 0;
	string first;
	for (size_t n = 0; n != exprs; ++n) {
		rxp r = g.any(depth);
		expr e = build(rs, r);
		bool some = false, no = false;
		for (auto& in : ins)
			for (size_t i = 0; i <= in.size(); ++i, ++checks) {
				auto want = naive(r, in, i);
				(want.empty() ? no : some) = true;
				if (want != dfa_ends(rs, e, in, i) && !bad++)
					first = show(r);
			}
		live += some && no;
	}
	ostringstream os;
	os << "checks " << checks << ", live expressions " << live << " of "
		<< exprs << ", first mismatch " << first;
	MESSAGE(os.str());
	CHECK(live * 3 > exprs);
	CHECK(bad == 0);
}

template <typename C>
set<size_t> ends_of(const rxp& r, const basic_string<C>& in, size_t i) {
	store<C> rs;
	auto want = naive(r, in, i);
	auto got = dfa_ends(rs, build(rs, r), in, i);
	CHECK(want == got);
	return got;
}

using S = set<size_t>;

rxp ident() {
	return mk(rx::cat, { rng('a', 'z'), mk(rx::star, { mk(rx::alt,
		{ rng('a', 'z'), rng('0', '9') }) }) });
}

char_set not_lower() {
	char_set s = char_set::range('a', 'z').complement(0xff);
	s.edge = true;
	return s;
}

} // namespace

TEST_SUITE("regular: similarity rules") {

	TEST_CASE("alt and conj are flat, sorted and without duplicates") {
		store<char> rs;
		expr a = rs.word("ab"), b = rs.word("cd"), c = rs.star(rs.word("x"));
		CHECK(rs.alt({ a, b }) == rs.alt({ b, a }));
		CHECK(rs.alt({ a, a }) == a);
		CHECK(rs.alt({ a, rs.alt({ b, c }) }) == rs.alt({ rs.alt({ c, a }), b }));
		CHECK(rs.conj({ a, rs.conj({ b, c }) }) == rs.conj({ c, b, a, c }));
		CHECK(rs.alt({}) == rs.empty_set());
		CHECK(rs.conj({}) == rs.all());
	}

	TEST_CASE("sets merge") {
		store<char> rs;
		CHECK(rs.alt({ rs.chars('a', 'c'), rs.chars('d', 'f') })
			== rs.chars('a', 'f'));
		CHECK(rs.conj({ rs.chars('a', 'm'), rs.chars('h', 'z') })
			== rs.chars('h', 'm'));
		CHECK(rs.conj({ rs.chars('a', 'c'), rs.chars('x', 'z') })
			== rs.empty_set());
		CHECK(rs.set(char_set::range('a', 'c').add('d', 'd'))
			== rs.chars('a', 'd'));
	}

	TEST_CASE("the empty set and the full set") {
		store<char> rs;
		expr a = rs.word("ab");
		CHECK(rs.alt({ a, rs.empty_set() }) == a);
		CHECK(rs.alt({ a, rs.all() }) == rs.all());
		CHECK(rs.conj({ a, rs.empty_set() }) == rs.empty_set());
		CHECK(rs.conj({ a, rs.all() }) == a);
		CHECK(rs.alt({ a, rs.neg(a) }) == rs.all());
		CHECK(rs.conj({ a, rs.neg(a) }) == rs.empty_set());
		CHECK(rs.cat(a, rs.empty_set()) == rs.empty_set());
		CHECK(rs.star(rs.any()) == rs.all());
		CHECK(rs.chars(0, 0xff) == rs.any());
	}

	TEST_CASE("negation, star and concatenation") {
		store<char> rs;
		expr a = rs.word("ab"), b = rs.word("c"), c = rs.word("d");
		CHECK(rs.neg(rs.neg(a)) == a);
		CHECK(rs.star(rs.star(a)) == rs.star(a));
		CHECK(rs.star(rs.empty_set()) == rs.epsilon());
		CHECK(rs.star(rs.epsilon()) == rs.epsilon());
		CHECK(rs.cat(rs.epsilon(), a) == a);
		CHECK(rs.cat(a, rs.epsilon()) == a);
		CHECK(rs.cat(rs.cat(a, b), c) == rs.cat(a, rs.cat(b, c)));
		CHECK(rs.word("abcd") == rs.seq({ a, b, c }));
		CHECK(rs.opt(a) == rs.alt({ rs.epsilon(), a }));
	}

	TEST_CASE("lookarounds") {
		store<char> rs;
		char_set full = char_set::range(0, 0xff);
		full.edge = true;
		CHECK(rs.ahead(full) == rs.epsilon());
		CHECK(rs.behind(full) == rs.epsilon());
		CHECK(rs.ahead({}) == rs.empty_set());
		CHECK(rs.ahead(char_set::of('a')) != rs.behind(char_set::of('a')));
		CHECK(rs.ahead(char_set::of('a')) == rs.ahead(char_set::of('a')));
	}

	TEST_CASE("equal expressions get the same id") {
		store<char32_t> rs;
		auto build_twice = [&] {
			return rs.conj({ rs.star(rs.chars(0x100, 0x10ffff)),
				rs.neg(rs.word(U"é\U0001F600")) });
		};
		size_t n = rs.size();
		expr a = build_twice();
		size_t m = rs.size();
		CHECK(build_twice() == a);
		CHECK(rs.size() == m);
		CHECK(m > n);
	}

	TEST_CASE("each kind of node made two times gets the same id") {
		store<char> rs;
		auto build = [&] {
			const expr a = rs.chars('a', 'c'), b = rs.chars('x', 'x');
			const expr look = rs.ahead(char_set::of('y')),
				back = rs.behind(char_set::at_edge());
			const expr ab = rs.cat(a, b), ba = rs.cat(b, a);
			return vector<expr>{ a, b, look, back, ab, ba,
				rs.cat(ab, rs.cat(ba, look)), rs.alt({ ab, ba, back }),
				rs.conj({ ab, rs.neg(ba) }), rs.star(ab), rs.neg(look),
				rs.alt({ rs.star(a), rs.conj({ back, look }) }) };
		};
		const vector<expr> first = build();
		const size_t count = rs.size();
		CHECK(build() == first);
		CHECK(rs.size() == count);
		// equal operands in another order, kind or set make another node
		CHECK(first[4] != first[5]);
		CHECK(rs.alt({ first[4], first[5] }) != rs.conj({ first[4], first[5] }));
		CHECK(rs.ahead(char_set::of('y')) != rs.ahead(char_set::of('z')));
	}
}

TEST_SUITE("regular: char sets") {

	TEST_CASE("union, intersection and complement") {
		char_set a = char_set::range(10, 20), b = char_set::range(21, 30);
		CHECK(a.unite(b) == char_set::range(10, 30));
		CHECK(a.intersect(b).none());
		CHECK(a.unite(b).intersect(char_set::range(15, 25))
			== char_set::range(15, 25));
		char_set c = a.complement(0xff);
		CHECK(c.edge);
		CHECK(c.ranges.size() == 2);
		CHECK(c.complement(0xff) == a);
		CHECK(char_set::range(0, 0xffffffff).complement(0xffffffff).ranges.empty());
		CHECK(char_set{}.complement(0xffffffff).full(0xffffffff));
		CHECK(a.contains(10));
		CHECK(a.contains(20));
		CHECK(!a.contains(21));
		CHECK(!a.contains(edge));
		CHECK(char_set::at_edge().contains(edge));
	}
}

TEST_SUITE("regular: matches") {

	TEST_CASE("an identifier that is not a keyword") {
		rxp kw = mk(rx::alt, { lit("and"), lit("or") });
		rxp r = mk(rx::conj, { ident(), mk(rx::neg, { kw }) });
		CHECK(ends_of<char>(r, "andy and", 0) == S{ 1, 2, 4 });
		CHECK(ends_of<char>(r, "andy and", 5) == S{ 6, 7 });
		CHECK(ends_of<char>(r, "or", 0) == S{ 1 });
	}

	TEST_CASE("a block comment") {
		rxp all = mk(rx::neg, { mk(rx::none) });
		rxp r = mk(rx::cat, { lit("/*"), mk(rx::neg, { mk(rx::cat,
			{ all, lit("*/"), all }) }), lit("*/") });
		CHECK(ends_of<char>(r, "/* a */ b */", 0) == S{ 7 });
		CHECK(ends_of<char>(r, "/**/", 0) == S{ 4 });
		CHECK(ends_of<char>(r, "/*/", 0) == S{});
	}

	TEST_CASE("a word boundary and the end of the input") {
		rxp word = mk(rx::cat, { mk(rx::behind, not_lower()), rng('a', 'z'),
			mk(rx::star, { rng('a', 'z') }), mk(rx::ahead, not_lower()) });
		CHECK(ends_of<char>(word, "abc d", 0) == S{ 3 });
		CHECK(ends_of<char>(word, "abc d", 1) == S{});
		CHECK(ends_of<char>(word, "abc d", 4) == S{ 5 });
		rxp at_end = mk(rx::cat, { lit("ab"), mk(rx::ahead, char_set::at_edge()) });
		CHECK(ends_of<char>(at_end, "ab", 0) == S{ 2 });
		CHECK(ends_of<char>(at_end, "abc", 0) == S{});
		rxp at_start = mk(rx::cat, { mk(rx::behind, char_set::at_edge()), lit("a") });
		CHECK(ends_of<char>(at_start, "aa", 0) == S{ 1 });
		CHECK(ends_of<char>(at_start, "aa", 1) == S{});
	}

	TEST_CASE("the empty word") {
		CHECK(ends_of<char>(mk(rx::eps), "abc", 3) == S{ 3 });
		CHECK(ends_of<char>(mk(rx::star, { chr('a') }), "aab", 0) == S{ 0, 1, 2 });
		CHECK(ends_of<char>(mk(rx::star, { chr('a') }), "", 0) == S{ 0 });
		CHECK(ends_of<char>(mk(rx::none), "", 0) == S{});
	}

	TEST_CASE("bytes above 127") {
		rxp r = mk(rx::star, { rng(0x80, 0xff) });
		CHECK(ends_of<char>(r, "\xc3\xa9" "a", 0) == S{ 0, 1, 2 });
		CHECK(ends_of<char>(mk(rx::neg, { r }), "\xc3" "a", 0) == S{ 2 });
	}

	TEST_CASE("characters above 255") {
		rxp r = mk(rx::cat, { rng(0x100, 0x10ffff), mk(rx::star, { mk(rx::alt,
			{ rng('a', 'z'), rng(0x1F600, 0x1F64F) }) }) });
		u32string in = U"Āa\U0001F600bé";
		CHECK(ends_of<char32_t>(r, in, 0) == S{ 1, 2, 3, 4 });
		CHECK(ends_of<char32_t>(r, in, 1) == S{});
		CHECK(ends_of<char32_t>(r, in, 2) == S{ 3, 4 });
		u32string top{ char32_t(0xffffffff), U'a' };
		rxp not_ascii = mk(rx::set, char_set::range(0, 0x7f).complement(0xffffffff));
		CHECK(ends_of<char32_t>(not_ascii, top, 0) == S{ 1 });
	}

	TEST_CASE("the longest match") {
		store<char> rs;
		expr r = rs.alt({ rs.word("a"), rs.word("abc"), rs.word("ab") });
		auto& d = rs.automaton(r);
		CHECK(d.longest("abcd", 0) == size_t(3));
		CHECK(!d.longest("abcd", 1));
		CHECK(&rs.automaton(r) == &d);
	}

	TEST_CASE("the previous character is given") {
		store<char> rs;
		char_set after;
		after.add('x', 'x');
		expr r = rs.cat(rs.behind(after), rs.word("a"));
		auto& d = rs.automaton(r);
		S got;
		d.ends(optional<char>('x'), string_view("ab"), [&](size_t k) { got.insert(k); });
		CHECK(got == S{ 1 });
		got.clear();
		d.ends(nullopt, string_view("ab"), [&](size_t k) { got.insert(k); });
		CHECK(got == S{});
	}
}

TEST_SUITE("regular: alphabets") {

	TEST_CASE("a byte DFA has a class for each byte") {
		store<char> rs;
		CHECK(rs.automaton(rs.chars('a', 'z')).classes() == 256);
	}

	TEST_CASE("the minterms of the char sets") {
		store<char32_t> rs;
		expr r = rs.alt({ rs.chars('a', 'z'), rs.cat(rs.chars('m', 'q'),
			rs.chars('a', 'z')) });
		auto& d = rs.automaton(r);
		// outside [a-z], [a-l] with [r-z], and [m-q]
		CHECK(d.classes() == 3);
		CHECK(d.class_of(U'b') == d.class_of(U'x'));
		CHECK(d.class_of(U'b') != d.class_of(U'n'));
		CHECK(d.class_of(U'0') == d.class_of(char32_t(0x10ffff)));
		CHECK(d.class_of(U'0') == d.class_of(char32_t(0xffffffff)));
		CHECK(d.class_of(U'0') != d.class_of(U'a'));
	}

	TEST_CASE("the states of a DFA are kept") {
		store<char32_t> rs;
		expr r = rs.star(rs.alt({ rs.word(U"ab"), rs.chars(0x100, 0x200) }));
		auto& d = rs.automaton(r);
		u32string in = U"abŐab";
		CHECK(d.longest(in, 0) == size_t(5));
		size_t states = d.states(), derivs = d.derivs();
		CHECK(d.longest(in, 0) == size_t(5));
		CHECK(d.states() == states);
		CHECK(d.derivs() == derivs);
	}
}

TEST_SUITE("regular: the DFA against a naive matcher") {

	TEST_CASE("bytes") {
		generator<char> g{ mt19937(7), { 'a', 'b', 'c', 0xe9, 0xff },
			{ 'a', 'b', 0xe9, 'z' } };
		compare(g, 1000, 4, 4);
	}

	TEST_CASE("bytes, deep expressions") {
		generator<char> g{ mt19937(11), { 'a', 'b', 0x80 }, { 'a', 'b', 0x80 } };
		compare(g, 400, 6, 4);
	}

	TEST_CASE("characters above 255") {
		generator<char32_t> g{ mt19937(13),
			{ 'a', 'b', 0xe9, 0x100, 0x1F600, 0x10ffff, 0xffffffff },
			{ 'a', 0x150, 0x1F600, 'z', 0xffffffff } };
		compare(g, 1000, 4, 4);
	}
}

TEST_SUITE("regular: continuations") {

	// the start accepts, and 'a' and 'x' continue the match
	template <typename C>
	expr two_words(store<C>& rs) {
		const C ab[] = { 'a', 'b', 'c', 'd', 'e', 'f' }, xy[] = { 'x', 'y' };
		return rs.alt({ rs.epsilon(), rs.word({ ab, 6 }), rs.word({ xy, 2 }) });
	}

	template <typename C>
	void check_stop() {
		const char_set both = char_set::of('a').unite(char_set::of('x'));
		store<C> full_rs, stop_rs, miss_rs;
		size_t full = 1 << 16, stop = 1 << 16, miss = 1 << 16;
		auto all = full_rs.automaton(two_words(full_rs)).continuations(full);
		auto part = stop_rs.automaton(two_words(stop_rs))
			.continuations(stop, code('a'));
		auto same = miss_rs.automaton(two_words(miss_rs))
			.continuations(miss, code('q'));
		REQUIRE(all);
		REQUIRE(part);
		REQUIRE(same);
		CHECK(*all == both);
		CHECK(*part == char_set::of('a'));
		CHECK(stop > full);
		CHECK(*same == both);
		CHECK(miss == full);
	}

	TEST_CASE("a stop character ends the walk, characters above 255") {
		check_stop<char32_t>();
	}

	TEST_CASE("a stop character ends the walk, bytes") {
		check_stop<char>();
	}
}
