// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for the rule descriptions that a TGF load with describe-rules keeps.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "format/tgf/tgf.h"

#include <memory>
#include <optional>
#include <string>

using namespace std;
using namespace idni;

namespace {

using element = rule_element<char, char>;
using alternative = rule_alternative<char, char>;
using form = element::form;

struct described {
	nonterminals<char> nts;
	optional<grammar<char>> g;
};

// The grammar keeps a reference to its table, so the table does not move.
unique_ptr<described> load(const string& src, bool describe = true,
	bool presplit = false)
{
	auto d = make_unique<described>();
	options_repository repo;
	options_scope scope(repo);
	REQUIRE(repo.declare(grammar_option_set()).has_value());
	repo.set("describe-rules", describe);
	auto gr = presplit ? tgf<char>::from_string_presplit(d->nts, src)
		: tgf<char>::from_string(d->nts, src);
	REQUIRE(gr.has_value());
	d->g.emplace(std::move(gr).value());
	return d;
}

const rule_description<char, char>& rule(described& d, const string& name) {
	REQUIRE(d.g->descriptions());
	auto it = d.g->descriptions()->find(d.nts.get(name));
	REQUIRE(it != d.g->descriptions()->end());
	return it->second;
}

string show(const alternative& a);

string show_alts(const vector<alternative>& alts) {
	string s;
	for (size_t i = 0; i != alts.size(); ++i)
		s += (i ? " | " : "") + show(alts[i]);
	return s;
}

string show(const element& e) {
	string text;
	switch (e.f) {
	case form::symbol:
		return e.sym.is_null() ? "null"
			: (e.label ? ":" : "") + e.sym.to_std_string();
	case form::terminal:
		// the empty string "" holds the null literal
		for (const auto& l : e.text) if (!l.is_null()) text += l.t();
		return "'" + text + "'";
	case form::group:     return "(" + show_alts(e.alts) + ")";
	case form::optional:  return "[" + show_alts(e.alts) + "]";
	case form::repeat:
		return "{" + show_alts(e.alts) + "}" + to_string(e.min);
	case form::lookahead: return ">(" + show_alts(e.alts) + ")";
	case form::negation:  return "~(" + show_alts(e.alts) + ")";
	}
	return "?";
}

string show(const alternative& a) {
	string s = a.guard.empty() ? "" : "[" + a.guard + "] ";
	if (a.conjunction) s += "& ";
	for (size_t i = 0; i != a.elements.size(); ++i)
		s += (i ? " " : "") + show(a.elements[i]);
	return s;
}

string show(described& d, const string& name) {
	return show_alts(rule(d, name).alts);
}

} // namespace

TEST_SUITE("rule descriptions") {
	TEST_CASE("the option false keeps no description") {
		auto d = load("start => 'a'.", false);
		CHECK_FALSE(d->g->descriptions());
		auto p = load("start => 'a'.", false, true);
		CHECK_FALSE(p->g->descriptions());
	}

	TEST_CASE("a plain sequence") {
		auto d = load("start => a 'x' b.\na => 'a'.\nb => 'b'.\n");
		CHECK(show(*d, "start") == "a 'x' b");
		CHECK(show(*d, "a") == "'a'");
		const auto& r = rule(*d, "start");
		CHECK(r.head.to_std_string() == "start");
		CHECK(d->g->descriptions()->size() == 3);
	}

	TEST_CASE("a terminal with an escape and an /i terminal") {
		auto d = load(R"(start => "a\tb" "Ab"/i 'c'/i.)");
		CHECK(show(*d, "start") == "'a\tb' 'Ab' 'c'");
	}

	TEST_CASE("an empty string terminal") {
		auto d = load(R"(start => "".)");
		CHECK(show(*d, "start") == "''");
	}

	// The parse gives a null of a sequence no child.
	TEST_CASE("a null in a sequence has no element") {
		auto d = load("start => s | n | z.\n"
			"s => 'a' null b \"\" \"\"* c null?.\n"
			"b => 'b'.\nc => 'c'.\nn => null.\nz => null \"\".\n");
		CHECK(show(*d, "s") == "'a' b c");
		CHECK(show(*d, "n") == "null");
		CHECK(show(*d, "z") == "");
	}

	TEST_CASE("a range gives the symbol of its class") {
		auto d = load("start => 'a'..'z'.");
		const auto& alts = rule(*d, "start").alts;
		REQUIRE(alts.size() == 1);
		REQUIRE(alts[0].elements.size() == 1);
		const element& e = alts[0].elements[0];
		CHECK(e.f == form::symbol);
		CHECK_FALSE(e.label);
		REQUIRE(e.sym.nt());
		CHECK(d->g->descriptions()->count(e.sym.n()) == 0);
	}

	TEST_CASE("an optional in both forms") {
		auto d = load("start => a? [a 'x'] (a | 'y')?.\na => 'a'.\n");
		CHECK(show(*d, "start") == "[a] [a 'x'] [a | 'y']");
	}

	TEST_CASE("a repeat with min 1 and min 0") {
		auto d = load("start => a+ a* {a 'x'} [{a}].\na => 'a'.\n");
		CHECK(show(*d, "start") == "{a}1 {a}0 {a 'x'}1 [{a}1]");
	}

	TEST_CASE("a group") {
		auto d = load("start => (a | 'x' a) 'y'.\na => 'a'.\n");
		CHECK(show(*d, "start") == "(a | 'x' a) 'y'");
	}

	TEST_CASE("a label, also a label used twice") {
		auto d = load("start => (a 'x'):lab | (a 'y'):lab | a:one 'z'.\n"
			"a => 'a'.\n");
		CHECK(show(*d, "start") == ":lab | :lab | :one 'z'");
		CHECK(show(*d, "lab") == "a 'x' | a 'y'");
		CHECK(show(*d, "one") == "a");
	}

	TEST_CASE("a lookahead") {
		auto d = load("start => 'a' !>'b' >('c' | 'd') 'c'.");
		CHECK(show(*d, "start") == "'a' >('b') >('c' | 'd') 'c'");
	}

	TEST_CASE("a negation") {
		auto d = load("start => ~b.\nb => 'b'.\n");
		CHECK(show(*d, "start") == "~(b)");
	}

	TEST_CASE("a conjunction keeps its first positive conjunct") {
		auto d = load("start => a 'x' & b | ~a & b.\n"
			"a => 'a'.\nb => 'a' 'x'.\n");
		CHECK(show(*d, "start") == "& a 'x' | & b");
	}

	TEST_CASE("a label in a later conjunct keeps its rule") {
		auto d = load("start => a & (a):lab.\na => 'a'.\n");
		CHECK(show(*d, "start") == "& a");
		CHECK(show(*d, "lab") == "a");
	}

	TEST_CASE("a guard") {
		auto d = load("@enable g.\nstart[g] => 'a'.\nstart => 'b' (a).\n"
			"a => 'a'.\n");
		CHECK(show(*d, "start") == "[g] 'a' | 'b' (a)");
	}

	TEST_CASE("a presplit load records into the same descriptions") {
		const string src = "start => a | b.\na => 'a'+.\n"
			"start => (a):lab.\nb => 'b'.\n";
		auto d = load(src);
		auto p = load(src, true, true);
		for (const string name : { "start", "a", "b", "lab" }) {
			CAPTURE(name);
			CHECK(show(*p, name) == show(*d, name));
		}
		CHECK(show(*p, "start") == "a | b | :lab");
		CHECK(p->g->descriptions()->size() == 4);
	}

	TEST_CASE("a rebuild for @enable and @variant keeps the descriptions") {
		auto d = load("@variants va: a; vb: b.\n"
			"start[a] => 'a'.\nstart[b] => 'b'.\n");
		REQUIRE(d->g->descriptions());
		const auto* kept = d->g->descriptions().get();
		REQUIRE(d->g->set_variant("vb").has_value());
		CHECK(d->g->descriptions().get() == kept);
		d->g->set_enabled_productions({ "a", "b" });
		CHECK(d->g->descriptions().get() == kept);
		grammar<char> moved(std::move(*d->g));
		CHECK(moved.descriptions().get() == kept);
		CHECK(show_alts(moved.descriptions()->at(d->nts.get("start"))
			.alts) == "[a] 'a' | [b] 'b'");
	}

	TEST_CASE("no helper rule has a description") {
		auto d = load("start => a? b* (a | b)+ {a} [b] 'x'/i \"ab\"/i "
			"!>'c' 'a'..'z' (a):lab.\na => 'a'.\nb => 'b'.\n");
		for (const auto& [id, r] : *d->g->descriptions()) {
			const string name = d->nts.get(id);
			CAPTURE(name);
			CHECK(name.rfind("__", 0) == string::npos);
			CHECK(r.head.n() == id);
		}
		CHECK(d->g->descriptions()->size() == 4);
	}
}
