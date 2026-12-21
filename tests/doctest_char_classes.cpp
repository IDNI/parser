// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Locks for the derived character class analysis.
//
// The analysis only reads a loaded grammar. It returns one entry per
// nonterminal it visited. An entry is derived (an accepted rule used by a
// rejected rule), inner (an accepted rule used only by accepted rules),
// unused (an accepted rule used by no source production) or rejected with
// a reason.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "testing.h"
#include "grammar_inspector.h"
#include "format/json/json.h"
#include "tgf/parser_gen.h"
#ifdef PROJECT_SOURCE_DIR
#include "fixtures/range_test_parser.generated.h"
#include "fixtures/xid_test_parser.generated.h"
#endif

#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace std;
using namespace idni;

#ifndef TAU_PARSER_UNICODE_VERSION
#define TAU_PARSER_UNICODE_VERSION 170000
#endif

static constexpr std::string_view expected_unicode_version() {
#if TAU_PARSER_UNICODE_VERSION == 170000
	return "17.0.0";
#elif TAU_PARSER_UNICODE_VERSION == 160000
	return "16.0.0";
#else
#error "TAU_PARSER_UNICODE_VERSION must be 170000 or 160000"
#endif
}

TEST_CASE("the selected Unicode class table version is reported") {
	CHECK(std::string_view(charclasses::unicode_version)
		== expected_unicode_version());
}

TEST_CASE("a class takes any integral code point type") {
	namespace uc = charclasses::unicode;
	CHECK(uc::isdigit(0x0661u));
	CHECK(uc::isdigit(static_cast<unsigned int>('7')));
	CHECK_FALSE(uc::isdigit(0x00B2u));
	CHECK(uc::isalpha(0x00C0u));
	CHECK(uc::isspace(0x3000u));
	CHECK(uc::isupper(char16_t{ 0x0410 }));
	CHECK(uc::islower(uint8_t{ 'a' }));
	CHECK(uc::isxdigit(0xFF21u));
	CHECK(uc::isalnum(0x4E00l));
	CHECK(uc::isblank(0x3000ull));
	CHECK(uc::iscntrl(0x85u));
	CHECK(uc::ispunct(0x00BFu));
	CHECK(uc::isgraph(0x1F600u));
	CHECK(uc::isprint(0x3000u));
	CHECK_FALSE(uc::isdigit(0x110000u));
	CHECK_FALSE(uc::isdigit(-1));
	CHECK(charclasses::isdigit(static_cast<unsigned int>('7')));
	CHECK_FALSE(charclasses::isdigit(0x0661u));
	CHECK(charclasses::isspace(uint16_t{ '\t' }));
	CHECK_FALSE(charclasses::isalpha(uint8_t{ 0xC0 }));
	CHECK(charclasses::isalpha('a'));
	CHECK(uc::isdigit(U'\u0661'));
}

#ifdef PROJECT_SOURCE_DIR

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

// A loaded grammar owns its nonterminals on the heap, so the grammar's
// reference to them survives moving the container.
struct loaded {
	unique_ptr<nonterminals<char>> nts = make_unique<nonterminals<char>>();
	optional<grammar<char>> g;
	explicit operator bool() const { return g.has_value(); }
	grammar<char>& operator*() { return *g; }
	const grammar<char>& operator*() const { return *g; }
};

// Each case loads its own grammar, so the file text is read once and kept.
static const string& read_source(const string& rel_path) {
	static map<string, string> cache;
	if (auto it = cache.find(rel_path); it != cache.end()) return it->second;
	ifstream ifs(string(PROJECT_SOURCE_DIR) + "/" + rel_path);
	REQUIRE(ifs.is_open());
	ostringstream ss;
	ss << ifs.rdbuf();
	return cache[rel_path] = ss.str();
}

static loaded load_tgf(const string& src) {
	loaded L;
	auto gr = tgf<char>::from_string(*L.nts, src);
	if (gr.has_value()) L.g.emplace(std::move(gr).value());
	return L;
}

// The terminal type is char32_t, as the tgf tool uses for its grammars.
struct loaded32 {
	unique_ptr<nonterminals<char, char32_t>> nts =
		make_unique<nonterminals<char, char32_t>>();
	optional<grammar<char, char32_t>> g;
};

static loaded32 load_tgf32(const string& src) {
	loaded32 L;
	auto gr = tgf<char, char32_t>::from_string(*L.nts, src);
	if (gr.has_value()) L.g.emplace(std::move(gr).value());
	return L;
}

template <typename T>
static set<string> names_of(const grammar<char, T>& g,
	typename cc_rule_info<T>::state want)
{
	set<string> r;
	for (const auto& e : g.derive_char_classes_report())
		if (e.st == want) r.insert(g.get_nts().get(e.nt));
	return r;
}

static string reason_of(const grammar<char>& g, const string& name) {
	for (const auto& e : g.derive_char_classes_report())
		if (g.get_nts().get(e.nt) == name) return e.reason;
	return "";
}

static bool has_reason(const grammar<char>& g, const string& reason) {
	for (const auto& e : g.derive_char_classes_report())
		if (e.st == cc_rule_info<char>::state::rejected
			&& e.reason == reason) return true;
	return false;
}

template <typename T>
static optional<cc_rule_info<T>> rule_of(const grammar<char, T>& g,
	const string& name)
{
	for (const auto& e : g.derive_char_classes_report())
		if (g.get_nts().get(e.nt) == name) return e;
	return nullopt;
}

// ---------------------------------------------------------------------------
// the JSON grammar
// ---------------------------------------------------------------------------

// An ambiguous expression grammar used by the TGF tests.
static const char* amb_tgf =
	"start => expr.\n"
	"expr => expr '+' expr | expr '*' expr | 'x'.\n";

static const set<string> json_derived = {
	"unescaped", "nonzerodigit", "ascii_digit", "ascii_xdigit",
	"esc", "__E____1", "__E_exponent_8"
};

static const set<string> json_inner = {
	"__N_2", "__E_unescaped_13", "__N_1", "__N_0", "zero"
};

// The JSON grammar from the TGF text and the generated grammar share the
// same rules, so the analysis must give the same report for both.
TEST_CASE("JSON TGF text: derived set is the JSON grammar table") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	CHECK(names_of<char>(*L, cc_rule_info<char>::state::derived)
		== json_derived);
}

TEST_CASE("JSON TGF text: inner set is the JSON grammar table") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	CHECK(names_of<char>(*L, cc_rule_info<char>::state::inner)
		== json_inner);
}

TEST_CASE("generated JSON grammar: derived set matches the TGF text") {
	const auto& g = json_parser_data::grammar();
	CHECK(names_of<char32_t>(g, cc_rule_info<char32_t>::state::derived)
		== json_derived);
}

TEST_CASE("generated JSON grammar: inner set matches the TGF text") {
	const auto& g = json_parser_data::grammar();
	CHECK(names_of<char32_t>(g, cc_rule_info<char32_t>::state::inner)
		== json_inner);
}

// The unescaped predicate accepts every character that is not a quote, a
// backslash, or an ASCII control character other than DEL.
TEST_CASE("unescaped predicate accepts plain, non-ASCII and DEL") {
	const auto& g = json_parser_data::grammar();
	optional<char_class_fn<char32_t>> fn;
	for (const auto& e : g.derive_char_classes_report())
		if (g.get_nts().get(e.nt) == "unescaped") fn = e.fn;
	REQUIRE(fn.has_value());
	CHECK((*fn)(U'a'));
	CHECK((*fn)(char32_t(0x00E9)));
	CHECK((*fn)(char32_t(0x007F)));
}

TEST_CASE("unescaped predicate rejects quote, backslash and a control char") {
	const auto& g = json_parser_data::grammar();
	optional<char_class_fn<char32_t>> fn;
	for (const auto& e : g.derive_char_classes_report())
		if (g.get_nts().get(e.nt) == "unescaped") fn = e.fn;
	REQUIRE(fn.has_value());
	CHECK_FALSE((*fn)(U'"'));
	CHECK_FALSE((*fn)(U'\\'));
	CHECK_FALSE((*fn)(char32_t(0x0001)));
}

// ---------------------------------------------------------------------------
// accept and reject cases
// ---------------------------------------------------------------------------

TEST_CASE("two rules that both use ascii are both derived") {
	loaded L = load_tgf(
		"@use char class any, ascii.\n"
		"start => x y.\n"
		"x => ascii & ~'a'.\n"
		"y => ascii & ~'b'.\n");
	REQUIRE(L.g.has_value());
	auto d = names_of<char>(*L, cc_rule_info<char>::state::derived);
	CHECK(d.count("x") == 1);
	CHECK(d.count("y") == 1);
}

TEST_CASE("a cycle is rejected with reason cycle") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => any & B.\n"
		"B => A.\n");
	REQUIRE(L.g.has_value());
	CHECK(has_reason(*L, "cycle"));
}

TEST_CASE("a rule with an off guard reads only the enabled production") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => 'a'.\n"
		"A[g] => \"bb\".\n");
	REQUIRE(L.g.has_value());
	auto e = rule_of<char>(*L, "A");
	REQUIRE(e.has_value());
	CHECK(e->st != cc_rule_info<char>::state::rejected);
	CHECK(e->fn('a'));
	CHECK_FALSE(e->fn('b'));
}

TEST_CASE("the same rule is rejected with sequence when the guard is on") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => 'a'.\n"
		"A[g] => \"bb\".\n");
	REQUIRE(L.g.has_value());
	L.g->productions_enable("g");
	auto e = rule_of<char>(*L, "A");
	REQUIRE(e.has_value());
	CHECK(e->st == cc_rule_info<char>::state::rejected);
	CHECK(e->reason == "sequence");
}

TEST_CASE("CSV TEXTDATA with the comma guard enabled") {
	loaded32 L = load_tgf32(read_source("src/format/csv/csv.tgf"));
	REQUIRE(L.g.has_value());
	L.g->set_enabled_productions({ "comma", "lf", "no_header" });
	auto e = rule_of<char32_t>(*L.g, "TEXTDATA");
	REQUIRE(e.has_value());
	CHECK(e->st == cc_rule_info<char32_t>::state::derived);
	CHECK_FALSE(e->fn(U','));
	CHECK(e->fn(U' '));
	CHECK(e->fn(U'a'));
	// printable() excludes tab in both guard states.
	CHECK_FALSE(e->fn(U'\t'));
	CHECK(e->guards.count("comma") == 1);
}

TEST_CASE("CSV TEXTDATA with the tab guard enabled") {
	loaded32 L = load_tgf32(read_source("src/format/csv/csv.tgf"));
	REQUIRE(L.g.has_value());
	L.g->set_enabled_productions({ "tab", "lf", "no_header" });
	auto e = rule_of<char32_t>(*L.g, "TEXTDATA");
	REQUIRE(e.has_value());
	CHECK(e->st == cc_rule_info<char32_t>::state::derived);
	CHECK(e->fn(U','));
	CHECK_FALSE(e->fn(U'\t'));
	CHECK(e->fn(U'a'));
	CHECK(e->guards.count("tab") == 1);
}

TEST_CASE("a @dynamic rule is rejected with reason dynamic") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"@dynamic d.\n"
		"start => d.\n"
		"d => 'a'.\n");
	REQUIRE(L.g.has_value());
	CHECK(reason_of(*L, "d") == "dynamic");
}

TEST_CASE("a zero literal is a class member") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => 'a'.\n"
		"A => '\\x00'.\n");
	REQUIRE(L.g.has_value());
	const auto A = rule_of<char>(*L, "A");
	REQUIRE(A.has_value());
	CHECK(A->st == cc_rule_info<char>::state::derived);
	CHECK(A->reason == "");
	CHECK(A->fn('\0'));
	CHECK(A->fn('a'));
	CHECK_FALSE(A->fn('b'));
}

TEST_CASE("a rule with no source production is rejected with reason no production") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => C.\n");
	REQUIRE(L.g.has_value());
	CHECK(reason_of(*L, "C") == "no production");
}

// A chain of single-character rules grows the copied predicate until it
// passes the construction budget.
static string chain_grammar(size_t n) {
	ostringstream os;
	os << "@use char class ascii.\n";
	os << "start => A" << n << ".\n";
	os << "A0 => ascii.\n";
	for (size_t i = 1; i <= n; ++i)
		os << "A" << i << " => A" << (i - 1) << ".\n";
	return os.str();
}

TEST_CASE("a predicate over the construction budget is rejected with reason too large") {
	loaded L = load_tgf(chain_grammar(200));
	REQUIRE(L.g.has_value());
	CHECK(has_reason(*L, "too large"));
}

// ---------------------------------------------------------------------------
// the TGF grammar
// ---------------------------------------------------------------------------

TEST_CASE("TGF grammar derives unescaped_c, unescaped_s and pat_char") {
	loaded L = load_tgf(read_source("src/format/tgf/tgf.tgf"));
	REQUIRE(L.g.has_value());
	auto d = names_of<char>(*L, cc_rule_info<char>::state::derived);
	CHECK(d.count("unescaped_c") == 1);
	CHECK(d.count("unescaped_s") == 1);
	CHECK(d.count("pat_char") == 1);
}

// ---------------------------------------------------------------------------
// recognition with the scanner off, on and on again
// ---------------------------------------------------------------------------

// Parses one input and returns whether it was accepted. The caller owns the
// parser, so the grammar can be switched between calls.
template <typename T>
static bool parses(parser<char, T>& p, const string& input,
	size_t start = SIZE_MAX)
{
	typename parser<char, T>::parse_options po;
	po.start = start;
	po.first_sets = false;
	auto shadow = p.parse(input.data(), input.size(), po);
	auto before = testing::snapshot<char, T>(shadow);
	po.first_sets = true;
	auto r = p.parse(input.data(), input.size(), po);
	CHECK(testing::snapshot<char, T>(r) == before);
	return r.found;
}

// The same cases must give the same answer off, on and on again. The second
// on pass must not grow G for characters that were seen before.
template <typename T>
static void same_on_off_on(grammar<char, T>& g,
	const vector<pair<string, bool>>& cases, size_t start = SIZE_MAX)
{
	parser<char, T> p(g, default_parser_options<char, T>());
	g.derive_char_classes(false);
	for (const auto& [in, want] : cases)
		CHECK(parses<T>(p, in, start) == want);
	g.derive_char_classes(true);
	for (const auto& [in, want] : cases)
		CHECK(parses<T>(p, in, start) == want);
	size_t g_on1 = grammar_inspector<char, T>(g).G().size();
	g.derive_char_classes(false);
	for (const auto& [in, want] : cases)
		CHECK(parses<T>(p, in, start) == want);
	g.derive_char_classes(true);
	for (const auto& [in, want] : cases)
		CHECK(parses<T>(p, in, start) == want);
	size_t g_on2 = grammar_inspector<char, T>(g).G().size();
	CHECK(g_on2 == g_on1);
}

TEST_CASE("JSON recognition is the same off, on and on again") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	same_on_off_on<char>(*L, {
		{ "\"abc\"", true },
		{ "{}", true },
		{ "[1,2.5,true,null]", true },
		{ "{\"a\":[1,2],\"b\":\"x\"}", true },
		{ "\"\\n\"", true },
		{ "\"a", false },
		{ "", false },
		{ "[1,]", false },
	});
}

TEST_CASE("CSV recognition with the comma guard is the same off, on and on again") {
	loaded32 L = load_tgf32(read_source("src/format/csv/csv.tgf"));
	REQUIRE(L.g.has_value());
	L.g->set_enabled_productions({ "comma", "lf", "no_header" });
	same_on_off_on<char32_t>(*L.g, {
		{ "a,b", true },
		{ "a,b,c\n1,2,3", true },
		{ "\"a,b\",c", true },
		{ "a\tb", false },
	});
}

TEST_CASE("CSV recognition with the tab guard is the same off, on and on again") {
	loaded32 L = load_tgf32(read_source("src/format/csv/csv.tgf"));
	REQUIRE(L.g.has_value());
	L.g->set_enabled_productions({ "tab", "lf", "no_header" });
	same_on_off_on<char32_t>(*L.g, {
		{ "a\tb", true },
		{ "a\tb\tc\n1\t2\t3", true },
		{ "a,b", true },
	});
}

TEST_CASE("TGF recognition is the same off, on and on again") {
	loaded L = load_tgf(read_source("src/format/tgf/tgf.tgf"));
	REQUIRE(L.g.has_value());
	same_on_off_on<char>(*L, {
		{ amb_tgf, true },
		{ "start => 'a'.", true },
		{ "=> 'a'.", false },
		{ "not a grammar", false },
	});
}

TEST_CASE("a derived class as the per-call start is the same off, on and on again") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	size_t u = L.g->nt("unescaped").n();
	same_on_off_on<char>(*L, {
		{ "a", true },
		{ "\"", false },
		{ "\\", false },
	}, u);
}

TEST_CASE("CSV guard change follows the guards with the scanner on") {
	loaded32 L = load_tgf32(read_source("src/format/csv/csv.tgf"));
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	p.get_grammar().set_enabled_productions({ "comma", "lf", "no_header" });
	p.get_grammar().derive_char_classes(true);
	CHECK(parses<char32_t>(p, "a,b"));
	CHECK_FALSE(parses<char32_t>(p, "a\tb"));
	p.get_grammar().set_enabled_productions({ "tab", "lf", "no_header" });
	CHECK(parses<char32_t>(p, "a\tb"));
	CHECK(parses<char32_t>(p, "a,b"));
	p.get_grammar().set_enabled_productions({ "comma", "lf", "no_header" });
	CHECK(parses<char32_t>(p, "a,b"));
	CHECK_FALSE(parses<char32_t>(p, "a\tb"));
}

TEST_CASE("a zero inside and at the end is the same off and on") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => x | x start.\n"
		"x => any.\n");
	REQUIRE(L.g.has_value());
	parser<char> p(*L.g);
	string zero_only(1, '\0');
	string zero_at_end = "a";
	zero_at_end.push_back('\0');
	string zero_inside = zero_at_end + "b";
	p.get_grammar().derive_char_classes(false);
	bool off_zero = parses<char>(p, zero_only);
	bool off_end = parses<char>(p, zero_at_end);
	bool off_inside = parses<char>(p, zero_inside);
	CHECK(off_zero);
	CHECK(off_end);
	CHECK(off_inside);
	p.get_grammar().derive_char_classes(true);
	CHECK(parses<char>(p, zero_only) == off_zero);
	CHECK(parses<char>(p, zero_at_end) == off_end);
	CHECK(parses<char>(p, zero_inside) == off_inside);
}

TEST_CASE("a malformed JSON string is rejected in both modes") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	parser<char> p(*L.g);
	p.get_grammar().derive_char_classes(false);
	CHECK_FALSE(parses<char>(p, "\"abc"));
	p.get_grammar().derive_char_classes(true);
	CHECK_FALSE(parses<char>(p, "\"abc"));
}

TEST_CASE("with the scanner on unescaped is a derived character class") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	L.g->derive_char_classes(true);
	size_t u = L.g->nt("unescaped").n();
	grammar_inspector<char, char> gi(*L.g);
	CHECK(gi.cc_fns().is_derived(u));
	CHECK(gi.cc_fns().is_fn(u));
	CHECK(L.g->is_cc_fn(u));
}

TEST_CASE("a rule grown by add_dynamic_production_from is rejected as dynamic") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => 'a'.\n");
	REQUIRE(L.g.has_value());
	auto l = L.g->nt("A");
	L.g->add_dynamic_production_from(l, "b");
	auto e = rule_of<char>(*L.g, "A");
	REQUIRE(e.has_value());
	CHECK(e->st == cc_rule_info<char>::state::rejected);
	CHECK(e->reason == "dynamic");
}

// ---------------------------------------------------------------------------
// tree equivalence with the scanner off and on
// ---------------------------------------------------------------------------

template <typename T>
static string tree_print(tref t) {
	if (!t) return "";
	return parser<char, T>::tree::get(t).print_to_str();
}

// Raw tree, shaped tree and terminals of one parse.
template <typename T>
static string tree_signature(typename parser<char, T>::result& r) {
	if (!r.found) return "reject";
	string s = "accept\nraw=" + tree_print<T>(r.get_tree2())
		+ "\nshaped=" + tree_print<T>(r.get_shaped_tree2())
		+ "\nterms=";
	auto ts = r.get_terminals();
	if constexpr (std::is_same_v<T, char>) s += string(ts.begin(), ts.end());
	else s += to_std_string(ts);
	return s;
}

template <typename T>
static void check_tree_equiv(grammar<char, T>& g,
	const vector<string>& inputs, bool ad, bool bin, parse_tree_path tp)
{
	set_grammar_option(g, "auto-disambiguate", ad);
	typename parser<char, T>::options o =
		default_parser_options<char, T>();
	o.binarize = bin;
	o.parse_opts.tree_path = tp;
	parser<char, T> p(g, o);
	for (const string& in : inputs) {
		g.derive_char_classes(false);
		auto off = p.parse(in.data(), in.size(), o.parse_opts);
		string so = tree_signature<T>(off);
		g.derive_char_classes(true);
		auto on = p.parse(in.data(), in.size(), o.parse_opts);
		string sn = tree_signature<T>(on);
		CHECK_MESSAGE(so == sn, (string("input: ") + in + " ad=" + to_string(ad)
			+ " bin=" + to_string(bin) + " tp=" + to_string((int)tp)
			+ "\noff: " + so + "\non:  " + sn));
	}
	g.derive_char_classes(false);
}

template <typename T>
static void check_all_modes(grammar<char, T>& g,
	const vector<string>& inputs)
{
	for (bool ad : { true, false })
	for (bool bin : { true, false })
	for (auto tp : { parse_tree_path::bintree_path,
		parse_tree_path::forest_path })
			check_tree_equiv<T>(g, inputs, ad, bin, tp);
}

// Every code point is put in one context the grammar uses. The tree must
// be the same off and on. A switch rebuilds the scan tables of the grammar,
// so all code points parse off first and then all parse on.
template <typename T>
static void check_cp_equiv(grammar<char, T>& g,
	const string& prefix, const string& suffix)
{
	set_grammar_option(g, "auto-disambiguate", true);
	typename parser<char, T>::options o =
		default_parser_options<char, T>();
	parser<char, T> p(g, o);
	vector<char32_t> cps;
	for (char32_t cp = 1; cp <= 0x2FF; ++cp) cps.push_back(cp);
	cps.push_back(0x4E2D);
	cps.push_back(0x1F600);
	vector<string> ins, offs;
	g.derive_char_classes(false);
	for (char32_t cp : cps) {
		ins.push_back(prefix + to_std_string(cp) + suffix);
		const string& in = ins.back();
		auto off = p.parse(in.data(), in.size(), o.parse_opts);
		offs.push_back(tree_signature<T>(off));
	}
	g.derive_char_classes(true);
	for (size_t i = 0; i != cps.size(); ++i) {
		const string& in = ins[i];
		const string& so = offs[i];
		auto on = p.parse(in.data(), in.size(), o.parse_opts);
		string sn = tree_signature<T>(on);
		CHECK_MESSAGE(so == sn, (string("cp: ") + to_string((int)cps[i]) + " input: " + in
			+ "\noff: " + so + "\non:  " + sn));
	}
	g.derive_char_classes(false);
}

// Error line, column and unexpected text of one parse.
template <typename T>
static string error_pos(grammar<char, T>& g, const string& in, bool on,
	parse_tree_path tp)
{
	g.derive_char_classes(on);
	typename parser<char, T>::options o =
		default_parser_options<char, T>();
	o.parse_opts.tree_path = tp;
	parser<char, T> p(g, o);
	auto r = p.parse(in.data(), in.size(), o.parse_opts);
	if (r.found) return "accept";
	string s = "L" + to_string(r.parse_error.line)
		+ " C" + to_string(r.parse_error.col) + " U[";
	for (const auto& l : r.parse_error.unexp) s += l.to_std_string();
	return s + "]";
}

TEST_CASE("JSON trees match off and on in every mode") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	check_all_modes<char>(*L, {
		"\"a\"", "\"\"", "\"\\n\\t\\\"\\\\/\"",
		"\"\\u0041\"", "\"\\u00e9\"", "\"\xc3\xa9\"",
		"\"\\uD83D\\uDE00\"", "0", "-0", "12", "1234567890",
		"1.5", "1e10", "1E-3", "1e+0", "true", "false",
		"null", "[]", "{}", "{\"a\":[1,2.5,true,null]}",
		"[ ]", "{ }", "\n\t1\r\n",
	});
}

TEST_CASE("CSV trees match off and on in every mode") {
	loaded32 L = load_tgf32(read_source("src/format/csv/csv.tgf"));
	REQUIRE(L.g.has_value());
	L.g->set_enabled_productions({ "comma", "lf", "no_header" });
	check_all_modes<char32_t>(*L.g, {
		"a,b", "a,b,c\n1,2,3", "\"a,b\",c", "\"c\\\"d\"",
		"\"a\nb\"", "\"\",\"\"", "a", ",", "\"a,b\"",
	});
	L.g->set_enabled_productions({ "tab", "lf", "no_header" });
	check_all_modes<char32_t>(*L.g, {
		"a\tb", "a\tb\tc\n1\t2\t3", "\"a\tb\",c", "a,b",
	});
}

TEST_CASE("TGF trees match off and on in every mode") {
	loaded L = load_tgf(read_source("src/format/tgf/tgf.tgf"));
	REQUIRE(L.g.has_value());
	check_all_modes<char>(*L, {
		amb_tgf,
		"start => 'a'.",
		"start => '\\n' | '\\x41' | 'a'.",
		"@use char class alpha.\nstart => alpha+.",
		"a => b. b => 'c'.",
	});
}

TEST_CASE("treemr trees match off and on in every mode") {
	loaded L = load_tgf(read_source("src/format/treemr/treemr.tgf"));
	REQUIRE(L.g.has_value());
	check_all_modes<char>(*L, {
		"rule >> digit > '1'",
		"rule > (^ digit+ term? $)",
		"row > cell ',' cell",
		"x > (^ a | ^ b)",
	});
}

TEST_CASE("JSON code points keep the same tree off and on") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	check_cp_equiv<char>(*L, "\"", "\"");
	check_cp_equiv<char>(*L, "", "");
	check_cp_equiv<char>(*L, "", "1");
	check_cp_equiv<char>(*L, "1e", "");
}

TEST_CASE("CSV code points keep the same tree off and on") {
	loaded32 L = load_tgf32(read_source("src/format/csv/csv.tgf"));
	REQUIRE(L.g.has_value());
	L.g->set_enabled_productions({ "comma", "lf", "no_header" });
	check_cp_equiv<char32_t>(*L.g, "", "");
	check_cp_equiv<char32_t>(*L.g, "a,", "");
	L.g->set_enabled_productions({ "tab", "lf", "no_header" });
	check_cp_equiv<char32_t>(*L.g, "", "");
}

TEST_CASE("TGF code points keep the same tree off and on") {
	loaded L = load_tgf(read_source("src/format/tgf/tgf.tgf"));
	REQUIRE(L.g.has_value());
	check_cp_equiv<char>(*L, "start => '", "'.");
	check_cp_equiv<char>(*L, "start => \"", "\".");
}

// The derived class hint reproduces the negation hint for a genuine
// negation rejection: the positives accept and a negated conjunct fires.
TEST_CASE("the error position and unexpected text are the same off and on") {
	loaded N = load_tgf(
		"@use char class digit.\n"
		"start => '0' | nzdigit digits.\n"
		"nzdigit => digit & ~'0'.\n"
		"digits => digit digits | null.\n");
	REQUIRE(N.g.has_value());
	loaded J = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(J.g.has_value());
	loaded32 C = load_tgf32(read_source("src/format/csv/csv.tgf"));
	REQUIRE(C.g.has_value());
	C.g->set_enabled_productions({ "comma", "lf", "no_header" });
	for (auto tp : { parse_tree_path::bintree_path,
		parse_tree_path::forest_path }) {
		CHECK(error_pos<char>(*N, "01", false, tp)
			== error_pos<char>(*N, "01", true, tp));
		CHECK(error_pos<char>(*J, "\"abc", false, tp)
			== error_pos<char>(*J, "\"abc", true, tp));
		CHECK(error_pos<char32_t>(*C.g, "\"a", false, tp)
			== error_pos<char32_t>(*C.g, "\"a", true, tp));
	}
}

// With the switch on the error names the character the derived class
// rejected. The switch is set on explicitly in every call.
TEST_CASE("the switch-on error text names the rejected character") {
	loaded S = load_tgf(
		"start => string.\n"
		"string => '\"' string_chars '\"'.\n"
		"string_chars => string_char string_chars | null.\n"
		"string_char => char_ | escape.\n"
		"char_ => ('a' | 'b' | 'c') & ~('\"' | '\\\\').\n"
		"escape => '\\\\' ('\"' | '\\\\').\n");
	REQUIRE(S.g.has_value());
	loaded J = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(J.g.has_value());
	string ctl1 = "\""; ctl1.push_back('\x01'); ctl1 += "\"";
	string ctl2 = "\""; ctl2.push_back('\x1F'); ctl2 += "\"";
	for (auto tp : { parse_tree_path::bintree_path,
		parse_tree_path::forest_path }) {
		CHECK(error_pos<char>(*S, "\"\"c\"", true, tp)
			== "L1 C3 U['c']");
		CHECK(error_pos<char>(*J, ctl1, true, tp)
			== "L1 C2 U['\\x01']");
		CHECK(error_pos<char>(*J, ctl2, true, tp)
			== "L1 C2 U['\\x1f']");
		CHECK(error_pos<char>(*J, "\"\\x\"", true, tp)
			== "L1 C3 U['x']");
	}
}

// ---------------------------------------------------------------------------
// dynamic growth, ambiguity, generation and copied classes
// ---------------------------------------------------------------------------

TEST_CASE("a dynamic_grow child is not a derived class") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => kw.\n"
		"kw => 'a' | 'b'.\n");
	REQUIRE(L.g.has_value());
	auto kw = L.g->nt("kw");
	parser<char>::options o = default_parser_options<char, char>();
	o.dynamic_grow_nts = { { L.g->nt("start").n(), kw.n() } };
	parser<char> p(*L.g, o);
	// the parser excludes a dynamic_grow child from the analysis
	CHECK_FALSE(grammar_inspector<char, char>(*L.g).cc_fns().is_derived(kw.n()));
	// a committed context value reaches the child as an ordinary rule
	dynamic_context<char> ctx;
	ctx.values[kw.n()].insert("while");
	parser<char>::parse_options po;
	po.dynamic_ctx = &ctx;
	auto parses_while = [&]() { return p.parse("while", 5, po).found; };
	L.g->derive_char_classes(false);
	bool off = parses_while();
	L.g->derive_char_classes(true);
	bool on = parses_while();
	CHECK(off);
	CHECK(on);
	CHECK(off == on);
}

TEST_CASE("add_dynamic on a derived rule is rejected as dynamic") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => 'a'.\n");
	REQUIRE(L.g.has_value());
	size_t a = L.g->nt("A").n();
	CHECK(grammar_inspector<char, char>(*L.g).cc_fns().is_derived(a));
	REQUIRE(L.g->add_dynamic("A", { "bb" }).has_value());
	auto e = rule_of<char>(*L.g, "A");
	REQUIRE(e.has_value());
	CHECK(e->st == cc_rule_info<char>::state::rejected);
	CHECK(e->reason == "dynamic");
	parser<char> p(*L.g);
	CHECK(parses<char>(p, "bb"));
}

TEST_CASE("an ambiguous derived rule keeps the same trees off and on") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => left | right.\n"
		"left => 'a'.\n"
		"right => 'a'.\n");
	REQUIRE(L.g.has_value());
	set_grammar_option(*L.g, "nodisambig-list", option_list{});
	check_all_modes<char>(*L.g, { "a" });
	set_grammar_option(*L.g, "nodisambig-list", option_list{ "A" });
	check_all_modes<char>(*L.g, { "a" });
}

// The generated header lands in a temp file, so the test reads it back.
static string generate_parser_text(const grammar<char>& g) {
	namespace fs = std::filesystem;
	parser_gen_options gopt;
	gopt.output_dir = fs::temp_directory_path().string() + "/";
	gopt.output = "derived_class_gen_test.generated.h";
	gopt.name = "derived_class_gen_test_parser";
	REQUIRE(generate_parser_cpp<char>("derived_class_gen_test.tgf", g, gopt)
		.has_value());
	ifstream in(gopt.output_dir + gopt.output);
	REQUIRE(in.is_open());
	ostringstream ss;
	ss << in.rdbuf();
	in.close();
	fs::remove(gopt.output_dir + gopt.output);
	return ss.str();
}

// The predefined class list of a generated header.
static string char_classes_text(const string& text) {
	auto b = text.find("predefined_char_classes");
	if (b == string::npos) return "";
	b = text.find("({", b);
	if (b == string::npos) return "";
	auto e = text.find("}", b);
	if (e == string::npos) return "";
	return text.substr(b, e - b + 1);
}

TEST_CASE("generated parser code is the same before and after a parse") {
	loaded L = load_tgf(read_source("src/format/json/json.tgf"));
	REQUIRE(L.g.has_value());
	L.g->derive_char_classes(true);
	string before = generate_parser_text(*L.g);
	CHECK(char_classes_text(before).find("unescaped") == string::npos);
	parser<char> p(*L.g);
	CHECK(parses<char>(p, "\"a\""));
	string after = generate_parser_text(*L.g);
	CHECK(before == after);
	CHECK(char_classes_text(after).find("unescaped") == string::npos);
}

TEST_CASE("the generated JSON grammar keeps the same trees off and on") {
	auto& g = json_parser_data::grammar();
	bool ad = g.opt().auto_disambiguate;
	option_list nd;
	for (size_t id : g.opt().nodisambig_list)
		nd.push_back(g.nt(id).to_std_string());
	set_grammar_option(g, "nodisambig-list", option_list{});
	check_all_modes<char32_t>(g, {
		"\"a\"", "\"\\n\\t\\\"\\\\/\"", "0", "-12.5e3",
		"true", "null", "[]", "{}", "{\"a\":[1,2.5,true,null]}",
		"\"a", "[1,]", "",
	});
	set_grammar_option(g, "auto-disambiguate", ad);
	set_grammar_option(g, "nodisambig-list", nd);
	g.derive_char_classes(true);
}

TEST_CASE("a byte 0xFF literal of a char grammar is a class member") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => A.\n"
		"A => 'a'.\n"
		"A => '\\xFF'.\n");
	REQUIRE(L.g.has_value());
	CHECK(reason_of(*L, "A") == "");
	const auto A = rule_of<char>(*L, "A");
	REQUIRE(A.has_value());
	CHECK(A->st == cc_rule_info<char>::state::derived);
	parser<char> p(*L);
	CHECK(p.parse("\xff", 1).found);
	CHECK(p.parse("a", 1).found);
	CHECK_FALSE(p.parse("b", 1).found);
}

// TGF cannot write the invalid value of char32_t, so the C++ API makes it.
TEST_CASE("an eof literal of char32_t is rejected with reason eof literal") {
	nonterminals<char, char32_t> nts;
	auto cc = predefined_char_classes<char, char32_t>({ "any" }, nts);
	prods<char, char32_t> ps, start(nts("start")), A(nts("A")), a(U'a'),
		bad(lit<char, char32_t>(static_cast<char32_t>(0xFFFFFFFF)));
	ps(start, A);
	ps(A, a);
	ps(A, bad);
	grammar<char, char32_t> g(nts, ps, start, cc);
	const auto r = rule_of<char32_t>(g, "A");
	REQUIRE(r.has_value());
	CHECK(r->st == cc_rule_info<char32_t>::state::rejected);
	CHECK(r->reason == "eof literal");
}

// bool has no invalid value, and true is T(-1), so true is no eof literal
TEST_CASE("a bool grammar takes the literal true in a class and a lookahead") {
	nonterminals<char, bool> nts;
	prods<char, bool> ps, start(nts("start")), A(nts("A")), la(nts("la")),
		zeros(nts("zeros")), one(lit<char, bool>(true)),
		zero(lit<char, bool>(false));
	ps(start, la + A + zeros);
	ps(la, ahead<char, bool>(one));
	ps(A, one);
	ps(zeros, zero + zeros | zero);
	grammar<char, bool> g(nts, ps, start, {});
	const auto r = rule_of<bool>(g, "A");
	REQUIRE(r.has_value());
	CHECK(r->st == cc_rule_info<bool>::state::derived);
	CHECK(r->reason == "");
	parser<char, bool>::options o;
	o.codec.decode = [](parser<char, bool>::input& in) {
		vector<bool> bits;
		for (int i = 7; i >= 0; --i) bits.push_back(in.cur() & (1 << i));
		return in.next(), bits;
	};
	parser<char, bool> p(g, o);
	CHECK(p.parse("\x80", 1).found);
	CHECK_FALSE(p.parse("\x00", 1).found);
	CHECK_FALSE(p.parse("\xC0", 1).found);
}

// false is also the value that fills the place after the last terminal
TEST_CASE("a bool grammar takes the literal false in a class and a lookahead") {
	parser<char, bool>::options o;
	o.codec.decode = [](parser<char, bool>::input& in) {
		vector<bool> bits;
		for (int i = 7; i >= 0; --i) bits.push_back(in.cur() & (1 << i));
		return in.next(), bits;
	};
	{
		nonterminals<char, bool> nts;
		prods<char, bool> ps, start(nts("start")), A(nts("A")),
			la(nts("la")), ones(nts("ones")),
			one(lit<char, bool>(true)), zero(lit<char, bool>(false));
		ps(start, la + A + ones);
		ps(la, ahead<char, bool>(zero));
		ps(A, zero);
		ps(ones, one + ones | one);
		grammar<char, bool> g(nts, ps, start, {});
		const auto r = rule_of<bool>(g, "A");
		REQUIRE(r.has_value());
		CHECK(r->st == cc_rule_info<bool>::state::derived);
		CHECK(r->reason == "");
		parser<char, bool> p(g, o);
		CHECK(p.parse("\x7F", 1).found);
		CHECK_FALSE(p.parse("\xFF", 1).found);
		CHECK_FALSE(p.parse("\x3F", 1).found);
	}
	for (bool want : { true, false }) {
		CAPTURE(want);
		nonterminals<char, bool> nts;
		prods<char, bool> ps, start(nts("start")), la(nts("la")),
			ones(nts("ones")), one(lit<char, bool>(true)),
			zero(lit<char, bool>(false));
		ps(start, ones + la);
		ps(la, want ? ahead<char, bool>(zero)
			: not_ahead<char, bool>(zero));
		ps(ones, one + ones | one);
		grammar<char, bool> g(nts, ps, start, {});
		parser<char, bool> p(g, o);
		CHECK(p.parse("\xFF", 1).found == !want);
	}
}

// Each case runs from memory with the derived classes off and on, and from
// a stream.
template <typename T>
static void zero_cases(const string& src,
	const vector<pair<string, bool>>& cases)
{
	CAPTURE(src);
	nonterminals<char, T> nts;
	auto gr = tgf<char, T>::from_string(nts, src);
	REQUIRE(gr.has_value());
	grammar<char, T> g = std::move(gr).value();
	same_on_off_on<T>(g, cases);
	parser<char, T> p(g, default_parser_options<char, T>());
	for (const auto& [in, want] : cases) {
		CAPTURE(in.size());
		istringstream is(in);
		CHECK(p.parse(is).found == want);
	}
}

TEST_CASE_TEMPLATE("a class takes a zero in the middle and at the end, and "
	"not the end of the input", T, char, char32_t)
{
	zero_cases<T>(
		"start => 'b' A 'b' | 'b' A | A.\n"
		"A => 'a' | '\\x00'.\n", {
		{ string("b\0b", 3), true }, { string("b\0", 2), true },
		{ string("\0", 1), true }, { "bab", true },
		{ "", false }, { "b", false }, { "bb", false },
		{ string("b\0\0", 3), false },
	});
}

TEST_CASE_TEMPLATE("a lookahead and a lookbehind take a zero, and not the "
	"edges of the input", T, char, char32_t)
{
	const string any = "@use char class any.\n";
	zero_cases<T>(any + "start => 'a' >'\\x00' any* | 'a' >'\\x00'.\n", {
		{ string("a\0", 2), true }, { string("a\0b", 3), true },
		{ "ab", false }, { "a", false },
	});
	zero_cases<T>(any + "start => 'a' !>'\\x00' any*.\n", {
		{ "a", true }, { "ab", true },
		{ string("a\0", 2), false }, { string("a\0b", 3), false },
	});
	zero_cases<T>(any + "start => any* <'\\x00' 'b'.\n", {
		{ string("\0b", 2), true }, { string("a\0b", 3), true },
		{ "ab", false }, { "b", false },
	});
	zero_cases<T>(any + "start => any* <!'\\x00' 'b'.\n", {
		{ "b", true }, { "ab", true },
		{ string("\0b", 2), false }, { string("a\0b", 3), false },
	});
}

TEST_CASE("an unused rule is not a character class") {
	loaded L = load_tgf(
		"@use char class any.\n"
		"start => 'a'.\n"
		"u => 'b'.\n");
	REQUIRE(L.g.has_value());
	auto e = rule_of<char>(*L, "u");
	REQUIRE(e.has_value());
	CHECK(e->st == cc_rule_info<char>::state::unused);
	size_t u = L.g->nt("u").n();
	CHECK_FALSE(grammar_inspector<char, char>(*L.g).cc_fns().is_derived(u));
	CHECK_FALSE(L.g->is_cc_fn(u));
}

TEST_CASE("a grammar built from copied cc_fns has no derived classes") {
	nonterminals<char> nts;
	prods<char> ps, start(nts("start")), A(nts("A"));
	char_class_fns<char> cc = predefined_char_classes<char>(
		{ "any" }, nts);
	ps(start, A);
	ps(A, prods<char>('a'));
	grammar<char> g1(nts, ps, start, cc);
	g1.derive_char_classes(true);
	size_t a = g1.nt("A").n();
	CHECK(grammar_inspector<char, char>(g1).cc_fns().is_derived(a));
	parser<char> p1(g1);
	REQUIRE(parses<char>(p1, "a"));

	grammar<char>::options opt;
	opt.derive_char_classes = false;
	grammar<char> g2(nts, ps, start,
		grammar_inspector<char, char>(g1).cc_fns(), opt);
	grammar_inspector<char, char> gi2(g2);
	CHECK_FALSE(gi2.cc_fns().is_derived(a));
	auto pit = gi2.cc_fns().ps.find(a);
	CHECK((pit == gi2.cc_fns().ps.end() || pit->second.empty()));
	g2.derive_char_classes(true);
	parser<char> p2(g2);
	CHECK(parses<char>(p2, "a"));
	CHECK_FALSE(parses<char>(p2, "b"));
}

// ---------------------------------------------------------------------------
// character class renames
// ---------------------------------------------------------------------------

TEST_CASE("a rename gives a class a new name") {
	loaded32 L = load_tgf32(
		"@use char class alpha as letter, space.\n"
		"start => letter+ (space letter+)*.\n");
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	CHECK(parses<char32_t>(p, "ab cd"));
	CHECK_FALSE(parses<char32_t>(p, "a1"));
}

TEST_CASE("a rename gives digit the name num") {
	loaded32 L = load_tgf32(
		"@use char class digit as num.\n"
		"start => num+.\n");
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	CHECK(parses<char32_t>(p, "123"));
	CHECK_FALSE(parses<char32_t>(p, "a"));
}

TEST_CASE("two existing classes swap their names") {
	loaded32 L = load_tgf32(
		"@use char classes digit as d, alpha as digit.\n"
		"start => 'x' d+ | 'y' digit+.\n");
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	CHECK(parses<char32_t>(p, "x12"));
	CHECK_FALSE(parses<char32_t>(p, "xa"));
	CHECK(parses<char32_t>(p, "yab"));
	CHECK_FALSE(parses<char32_t>(p, "y1"));
}

// True when a grammar load fails with an error whose message holds msg and
// the name.
static bool load_error(const string& src, const string& msg,
	const string& name)
{
	nonterminals<char, char32_t> nts;
	auto res = tgf<char, char32_t>::from_string(nts, src);
	if (res.has_value()) return false;
	const auto& r = res.report();
	for (size_t i = 0; i < r.nodes().size(); ++i) {
		if (!diagnostics::is_error(r.nodes()[i].tag)) continue;
		auto m = r.format_message(i);
		if (m.find(msg) != string::npos
			&& m.find(name) != string::npos) return true;
	}
	return false;
}

TEST_CASE("the old name of a renamed class in a rule is an error") {
	CHECK(load_error(
		"@use char class alpha as letter.\n"
		"start => alpha.\n",
		"used by its old name", "alpha"));
}

TEST_CASE("the old name listed beside the rename is an error") {
	CHECK(load_error(
		"@use char class alpha as letter, alpha.\n"
		"start => alpha letter.\n",
		"listed again", "alpha"));
}

TEST_CASE("one new name used twice is an error that names it") {
	CHECK(load_error(
		"@use char class digit, alpha as digit.\n"
		"start => digit.\n",
		"used twice", "digit"));
	CHECK(load_error(
		"@use char class alpha as x, digit as x.\n"
		"start => x.\n",
		"used twice", "x"));
}

TEST_CASE("one class listed two times is an error") {
	CHECK(load_error(
		"@use char classes digit, digit.\n"
		"start => digit.\n",
		"used twice", "digit"));
}

// True when a grammar load reports a warning whose message holds msg.
static bool load_warning(const string& src, const string& msg) {
	nonterminals<char, char32_t> nts;
	auto res = tgf<char, char32_t>::from_string(nts, src);
	const auto& r = res.report();
	for (size_t i = 0; i < r.nodes().size(); ++i)
		if (diagnostics::is_warning(r.nodes()[i].tag)
			&& r.format_message(i).find(msg) != string::npos)
				return true;
	return false;
}

TEST_CASE("a name used twice gets the error and no unproductive warning") {
	const string src =
		"@use char classes digit, alpha as digit.\n"
		"start => digit+.\n";
	CHECK(load_error(src, "used twice", "digit"));
	CHECK_FALSE(load_warning(src, "Unproductive nonterminal"));
}

// True when a report holds an error whose message holds msg and the name.
static bool report_error(const diagnostics::report& r, const string& msg,
	const string& name)
{
	for (size_t i = 0; i < r.nodes().size(); ++i) {
		if (!diagnostics::is_error(r.nodes()[i].tag)) continue;
		auto m = r.format_message(i);
		if (m.find(msg) != string::npos
			&& m.find(name) != string::npos) return true;
	}
	return false;
}

// True when the class loaded under name accepts c.
static bool accepts(const char_class_fns<char>& cc, nonterminals<char>& nts,
	const string& name, char c)
{
	auto it = cc.fns.find(nts.get(name));
	return it != cc.fns.end() && it->second(c);
}

TEST_CASE("a rename in the API loads its class under the new name") {
	nonterminals<char> nts;
	diagnostics::report rep;
	auto cc = predefined_char_classes<char>({ "alpha" },
		{ { "digit", "d" } }, nts, &rep);
	CHECK_FALSE(rep.has_error());
	CHECK(accepts(cc, nts, "alpha", 'a'));
	CHECK(accepts(cc, nts, "d", '5'));
	CHECK_FALSE(accepts(cc, nts, "d", 'a'));
	CHECK_FALSE(cc.is_fn(nts.get("digit")));
	CHECK(cc.renamed.at(nts.get("d")) == "digit");
}

TEST_CASE("a class in the names and in the renames loads only renamed") {
	nonterminals<char> nts;
	diagnostics::report rep;
	auto cc = predefined_char_classes<char>({ "digit" },
		{ { "digit", "d" } }, nts, &rep);
	CHECK_FALSE(rep.has_error());
	CHECK(accepts(cc, nts, "d", '5'));
	CHECK_FALSE(cc.is_fn(nts.get("digit")));
}

TEST_CASE("two classes swap their names in the API") {
	nonterminals<char> nts;
	diagnostics::report rep;
	auto cc = predefined_char_classes<char>({},
		{ { "digit", "alpha" }, { "alpha", "digit" } }, nts, &rep);
	CHECK_FALSE(rep.has_error());
	CHECK(accepts(cc, nts, "alpha", '5'));
	CHECK_FALSE(accepts(cc, nts, "alpha", 'a'));
	CHECK(accepts(cc, nts, "digit", 'a'));
	CHECK_FALSE(accepts(cc, nts, "digit", '5'));
}

TEST_CASE("two renames to one name are an error in the API") {
	nonterminals<char> nts;
	diagnostics::report rep;
	auto cc = predefined_char_classes<char>({},
		{ { "digit", "x" }, { "alpha", "x" } }, nts, &rep);
	CHECK(report_error(rep, "used twice", "x"));
	CHECK_FALSE(cc.is_fn(nts.get("x")));
}

TEST_CASE("a rename to the name of a kept class is an error in the API") {
	nonterminals<char> nts;
	diagnostics::report rep;
	auto cc = predefined_char_classes<char>({ "digit" },
		{ { "alpha", "digit" } }, nts, &rep);
	CHECK(report_error(rep, "used twice", "digit"));
	CHECK_FALSE(cc.is_fn(nts.get("digit")));
}

TEST_CASE("an unknown renamed class is an error in the API") {
	nonterminals<char> nts;
	diagnostics::report rep;
	predefined_char_classes<char>({}, { { "nosuch", "x" } }, nts, &rep);
	CHECK(report_error(rep, "unknown character class", "nosuch"));
}

TEST_CASE("the generated parser gives the renames as a map") {
	loaded L = load_tgf(
		"@use char classes alpha, digit as d.\n"
		"start => alpha d.\n");
	REQUIRE(L.g.has_value());
	string text = generate_parser_text(*L.g);
	CHECK(text.find("\t\t\"alpha\",\n\t}, {\n"
		"\t\t{ \"digit\", \"d\" },\n\t}, nts());") != string::npos);
}

TEST_CASE("the generated parser of a grammar without renames has no map") {
	loaded L = load_tgf(
		"@use char classes alpha, digit.\n"
		"start => alpha digit.\n");
	REQUIRE(L.g.has_value());
	string text = generate_parser_text(*L.g);
	auto b = text.find("predefined_char_classes");
	REQUIRE(b != string::npos);
	auto call = text.substr(b, text.find("nts());", b) - b);
	CHECK(call.find("\t\t\"digit\",\n\t}, ") != string::npos);
	CHECK(call.find("}, {") == string::npos);
}

// ---------------------------------------------------------------------------
// plain and unicode character classes
// ---------------------------------------------------------------------------

TEST_CASE("plain classes answer as cctype for char and char32_t") {
	for (int c = 0; c < 0x80; ++c) {
		auto ch = static_cast<char>(c);
		auto cp = static_cast<char32_t>(c);
		CHECK(charclasses::isalpha<char32_t>(cp) == charclasses::isalpha<char>(ch));
		CHECK(charclasses::isdigit<char32_t>(cp) == charclasses::isdigit<char>(ch));
		CHECK(charclasses::isspace<char32_t>(cp) == charclasses::isspace<char>(ch));
		CHECK(charclasses::isprint<char32_t>(cp) == charclasses::isprint<char>(ch));
		CHECK(charclasses::ispunct<char32_t>(cp) == charclasses::ispunct<char>(ch));
		CHECK(charclasses::unicode::isalpha<char>(ch) == charclasses::isalpha<char>(ch));
		CHECK(charclasses::unicode::isdigit<char>(ch) == charclasses::isdigit<char>(ch));
		CHECK(charclasses::unicode::isprint<char>(ch) == charclasses::isprint<char>(ch));
		CHECK(charclasses::unicode::ispunct<char32_t>(cp) == charclasses::ispunct<char>(ch));
	}
}

TEST_CASE("a code point above U+007F is in no plain class") {
	for (char32_t cp : { char32_t(0x0663), char32_t(0x00C0),
		char32_t(0x3000), char32_t(0x4E00) })
	{
		CHECK_FALSE(charclasses::isalnum<char32_t>(cp));
		CHECK_FALSE(charclasses::isalpha<char32_t>(cp));
		CHECK_FALSE(charclasses::isdigit<char32_t>(cp));
		CHECK_FALSE(charclasses::isspace<char32_t>(cp));
		CHECK_FALSE(charclasses::isblank<char32_t>(cp));
		CHECK_FALSE(charclasses::isupper<char32_t>(cp));
		CHECK_FALSE(charclasses::isgraph<char32_t>(cp));
		CHECK_FALSE(charclasses::isprint<char32_t>(cp));
	}
}

TEST_CASE("unicode classes use the Unicode table for char32_t") {
	using namespace charclasses;
	CHECK(unicode::isdigit<char32_t>(0x0663));
	CHECK(unicode::isxdigit<char32_t>(0x0663));
	CHECK(unicode::isalnum<char32_t>(0x0663));
	CHECK_FALSE(unicode::isalpha<char32_t>(0x0663));
	CHECK(unicode::isalpha<char32_t>(0x00C0));
	CHECK(unicode::isupper<char32_t>(0x00C0));
	CHECK_FALSE(unicode::islower<char32_t>(0x00C0));
	CHECK(unicode::isspace<char32_t>(0x3000));
	CHECK(unicode::isblank<char32_t>(0x3000));
	CHECK(unicode::isprint<char32_t>(0x3000));
	CHECK_FALSE(unicode::isgraph<char32_t>(0x3000));
	CHECK(unicode::isalpha<char32_t>(0x4E00));
	CHECK(unicode::isgraph<char32_t>(0x4E00));
	CHECK_FALSE(unicode::ispunct<char32_t>(0x4E00));
	CHECK_FALSE(unicode::iscntrl<char32_t>(0x4E00));
	CHECK_FALSE(unicode::isprint<char32_t>(0x110000));
}

TEST_CASE("a grammar uses unicode_digit and digit side by side") {
	loaded32 L = load_tgf32(
		"@use char class digit, unicode_digit, unicode_alpha, space.\n"
		"start => plain | uni.\n"
		"plain => 'p' space digit+.\n"
		"uni   => 'u' space (unicode_digit | unicode_alpha)+.\n");
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	CHECK(parses<char32_t>(p, "p 123"));
	CHECK_FALSE(parses<char32_t>(p, "p ٣"));
	CHECK(parses<char32_t>(p, "u 12٣"));
	CHECK(parses<char32_t>(p, "u À一"));
	CHECK_FALSE(parses<char32_t>(p, "u 　"));
}

TEST_CASE("a grammar with unicode_printable parses char input as printable") {
	loaded L = load_tgf(
		"@use char class unicode_printable.\n"
		"start => unicode_printable+.\n");
	REQUIRE(L.g.has_value());
	parser<char> p(*L, default_parser_options<char, char>());
	CHECK(parses<char>(p, "a b!"));
	CHECK_FALSE(parses<char>(p, "a\tb"));
}

TEST_CASE("a rename gives a Unicode class a new name") {
	loaded32 L = load_tgf32(
		"@use char class unicode_alpha as letter, space.\n"
		"start => letter+ (space letter+)*.\n");
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	CHECK(parses<char32_t>(p, "aÀ 一"));
	CHECK_FALSE(parses<char32_t>(p, "a1"));
}

TEST_CASE("a rename can take the name of a predefined class") {
	loaded32 L = load_tgf32(
		"@use char class unicode_digit as digit.\n"
		"start => digit+.\n");
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	CHECK(parses<char32_t>(p, "1٣"));
	CHECK_FALSE(parses<char32_t>(p, "a"));
}

TEST_CASE("a Unicode class and a plain class swap their names") {
	loaded32 L = load_tgf32(
		"@use char classes digit as ascii_digit, unicode_digit as digit.\n"
		"start => 'a' ascii_digit+ | 'u' digit+.\n");
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	CHECK(parses<char32_t>(p, "a123"));
	CHECK_FALSE(parses<char32_t>(p, "a1٣"));
	CHECK(parses<char32_t>(p, "u1٣"));
	CHECK_FALSE(parses<char32_t>(p, "ux"));
}

TEST_CASE("the XID classes follow DerivedCoreProperties for char32_t") {
	namespace uc = charclasses::unicode;
	CHECK(uc::isxid_start<char32_t>(U'A'));
	CHECK(uc::isxid_continue<char32_t>(U'A'));
	CHECK_FALSE(uc::isxid_start<char32_t>(U'_'));
	CHECK(uc::isxid_continue<char32_t>(U'_'));
	CHECK_FALSE(uc::isxid_start<char32_t>(0x00B7));
	CHECK(uc::isxid_continue<char32_t>(0x00B7));
	// U+037A has ID_Start, but no XID_Start.
	CHECK_FALSE(uc::isxid_start<char32_t>(0x037A));
	CHECK(uc::isxid_start<char32_t>(0x4E00));
	CHECK(uc::isxid_start<char32_t>(0xA014));
	CHECK(uc::isxid_continue(0x0300u));
	CHECK(uc::isxid_continue(0x036Fu));
	CHECK_FALSE(uc::isxid_start(0x036Fu));
	CHECK_FALSE(uc::isxid_continue<char32_t>(0x110000));
}

TEST_CASE("the XID classes of char answer only for ASCII") {
	namespace uc = charclasses::unicode;
	for (int c = 0; c < 0x80; ++c) {
		CAPTURE(c);
		const auto ch = static_cast<char>(c);
		CHECK(uc::isxid_start<char>(ch)
			== uc::isxid_start<char32_t>(static_cast<char32_t>(c)));
		CHECK(uc::isxid_continue<char>(ch)
			== uc::isxid_continue<char32_t>(static_cast<char32_t>(c)));
	}
	CHECK_FALSE(uc::isxid_start<char>(static_cast<char>(0xC3)));
	CHECK_FALSE(uc::isxid_continue<char>(static_cast<char>(0xB7)));
}

// An identifier list, with the cases that each XID grammar must give.
static const char* xid_grammar =
	"@use char class unicode_xid_start, unicode_xid_continue.\n"
	"start => id (' ' id)*.\n"
	"id    => unicode_xid_start unicode_xid_continue*.\n";

static const vector<pair<string, bool>> xid_cases = {
	{ "abc", true }, { "a_1 Z9", true }, { "\u4E00\u00B7", true },
	{ "\uA014\u0300\u036F", true }, { "a\u00B7b", true },
	{ "_a", false }, { "1a", false }, { "\u00B7a", false },
	{ "\u037A", false }, { "a\u037A", false }, { "a-b", false } };

template <typename P>
static void check_xid_cases(P& p) {
	for (const auto& [in, ok] : xid_cases) {
		CAPTURE(in);
		CHECK(p.parse(in.data(), in.size()).found == ok);
	}
}

TEST_CASE("a grammar uses unicode_xid_start and unicode_xid_continue") {
	loaded32 L = load_tgf32(xid_grammar);
	REQUIRE(L.g.has_value());
	parser<char, char32_t> p(*L.g, default_parser_options<char, char32_t>());
	for (const auto& [in, ok] : xid_cases) {
		CAPTURE(in);
		CHECK(parses<char32_t>(p, in) == ok);
	}
}

TEST_CASE("a char grammar with the XID classes takes ASCII identifiers") {
	loaded L = load_tgf(xid_grammar);
	REQUIRE(L.g.has_value());
	parser<char> p(*L, default_parser_options<char, char>());
	CHECK(parses<char>(p, "abc a_1 Z9"));
	CHECK_FALSE(parses<char>(p, "_a"));
	CHECK_FALSE(parses<char>(p, "a\u00B7b"));
}

// ---------------------------------------------------------------------------
// code point ranges
// ---------------------------------------------------------------------------

// The parts of a grammar with three ranges, so a test can build a second
// grammar from the same parts. The table is on the heap, so a moved
// grammar keeps it.
struct range_parts {
	shared_ptr<nonterminals<char, char32_t>> nts =
		make_shared<nonterminals<char, char32_t>>();
	char_class_fns<char32_t> cc;
	prods<char, char32_t> ps, start;
};

// start => low | wrap | mid | 'ę' mid. wrap => high. mid has the stable
// name. The terminal is above U+00FF, so a cut char shows in the header.
static range_parts make_range_parts() {
	range_parts R;
	auto& nts = *R.nts;
	R.cc = predefined_char_classes<char, char32_t>({}, nts);
	REQUIRE(add_char_class_range<char, char32_t>(R.cc, nts, 0x0, 0x41,
		"low").has_value());
	REQUIRE(add_char_class_range<char, char32_t>(R.cc, nts, 0xE0, 0xE5)
		.has_value());
	REQUIRE(add_char_class_range<char, char32_t>(R.cc, nts, 0x1F600,
		0x10FFFF, "high").has_value());
	prods<char, char32_t> low(nts("low")), high(nts("high")),
		mid(nts("__E_range_00E0_00E5")), wrap(nts("wrap"));
	R.start = prods<char, char32_t>(nts("start"));
	R.ps(R.start, low | wrap | mid
		| prods<char, char32_t>(U'\u0119') + mid);
	R.ps(wrap, high);
	return R;
}

static grammar<char, char32_t> make_range_grammar(const range_parts& R,
	const char_class_fns<char32_t>& cc)
{
	return grammar<char, char32_t>(R.nts, R.ps, R.start, cc);
}

// UTF-8 text of each case and whether the grammar takes it.
static const vector<pair<string, bool>> range_cases = {
	{ string(1, '\0'), true },          // U+0000, the low end of low
	{ "A", true }, { "B", false },      // the high end of low, its neighbor
	{ "\xC3\x9F", false },              // U+00DF, below mid
	{ "\xC3\xA0", true },               // U+00E0
	{ "\xC3\xA5", true },               // U+00E5
	{ "\xC3\xA6", false },              // U+00E6, above mid
	{ "\xF0\x9F\x97\xBF", false },      // U+1F5FF, below high
	{ "\xF0\x9F\x98\x80", true },       // U+1F600, 4-byte UTF-8
	{ "\xF4\x8F\xBF\xBF", true },       // U+10FFFF
	{ "AA", false },
	{ "\xC4\x99\xC3\xA0", true },       // U+0119 U+00E0
	{ "\xC3\xA9\xC3\xA0", false },      // U+00E9 U+00E0
};

template <typename P>
static void check_range_cases(P& p) {
	for (const auto& [in, ok] : range_cases) {
		CAPTURE(in);
		auto r = p.parse(in.data(), in.size());
		CHECK(r.found == ok);
	}
}

static void check_range_grammar(grammar<char, char32_t>& g) {
	parser<char, char32_t> p(g, default_parser_options<char, char32_t>());
	check_range_cases(p);
}

// The predicate of the class named name, at both ends and the neighbors.
static void check_range_bounds(const char_class_fns<char32_t>& cc,
	nonterminals<char, char32_t>& nts, const string& name,
	char32_t lo, char32_t hi)
{
	size_t nt = nts.get(name);
	REQUIRE(cc.is_range(nt));
	CHECK(cc.ranges.at(nt) == pair<char32_t, char32_t>{ lo, hi });
	const auto& fn = cc.fns.at(nt);
	CHECK(fn(lo));
	CHECK(fn(hi));
	if (lo > 0) CHECK_FALSE(fn(lo - 1));
	CHECK_FALSE(fn(hi + 1));
}

TEST_CASE("a range class accepts its ends and rejects the neighbors") {
	range_parts R = make_range_parts();
	check_range_bounds(R.cc, *R.nts, "low", 0x0, 0x41);
	check_range_bounds(R.cc, *R.nts, "__E_range_00E0_00E5", 0xE0, 0xE5);
	check_range_bounds(R.cc, *R.nts, "high", 0x1F600, 0x10FFFF);
	auto g = make_range_grammar(R, R.cc);
	check_range_grammar(g);
}

TEST_CASE("an ASCII range works with char terminals") {
	nonterminals<char> nts;
	auto cc = predefined_char_classes<char>({}, nts);
	auto d = add_char_class_range<char>(cc, nts, '0', '9', "dig");
	REQUIRE(d.has_value());
	CHECK(*d == nts.get("dig"));
	prods<char> ps, start(nts("start")), dig(nts("dig"));
	ps(start, dig + dig);
	grammar<char> g(nts, ps, start, cc);
	parser<char> p(g);
	CHECK(parses<char>(p, "09"));
	CHECK(parses<char>(p, "50"));
	CHECK_FALSE(parses<char>(p, "/0"));
	CHECK_FALSE(parses<char>(p, "9:"));
}

TEST_CASE("a byte range of char terminals ends at 0xFF") {
	nonterminals<char> nts;
	auto cc = predefined_char_classes<char>({}, nts);
	CHECK(add_char_class_range<char>(cc, nts, 'a', 0x80, "r").has_value());
	auto r = add_char_class_range<char>(cc, nts, 0x20, 0x100);
	CHECK(report_error(r.report(), "above the terminal type", "0x100"));
	CHECK(report_error(r.report(), "above the terminal type", "0xFF"));
	CHECK_FALSE(r.has_value());
	CHECK(cc.ranges.size() == 1);
	auto ascii = add_char_class_range<char>(cc, nts, 0x0, 0x7F);
	REQUIRE(ascii.has_value());
	CHECK(nts.get(*ascii) == "__E_range_0000_007F");
	auto tail = add_char_class_range<char>(cc, nts, 0x80, 0xBF);
	REQUIRE(tail.has_value());
	CHECK(nts.get(*tail) == "__E_range_x80_xBF");
	CHECK(cc.ranges.at(*tail) == pair<char, char>{ '\x80', '\xBF' });
	const auto& t = cc.fns.at(*tail);
	CHECK(t('\x80'));
	CHECK(t('\xBF'));
	CHECK_FALSE(t('\x7F'));
	CHECK_FALSE(t('\xC0'));
	CHECK_FALSE(t('a'));
}

// a signed char stores 0xFF as -1, so a signed compare matches nothing here
TEST_CASE("a byte range of char terminals crosses 0x7F") {
	nonterminals<char> nts;
	auto cc = predefined_char_classes<char>({}, nts);
	auto wide = add_char_class_range<char>(cc, nts, 0x20, 0xFF);
	REQUIRE(wide.has_value());
	CHECK(nts.get(*wide) == "__E_range_x20_xFF");
	const auto& w = cc.fns.at(*wide);
	for (char c : { ' ', '~', '\x7F', '\x80', '\xFE', '\xFF' }) {
		CAPTURE(static_cast<int>(static_cast<unsigned char>(c)));
		CHECK(w(c));
	}
	CHECK_FALSE(w('\x1F'));
	CHECK_FALSE(w('\0'));
	prods<char> ps, start(nts("start")), tail(nts("tail")),
		x(nts("__E_range_x20_xFF"));
	REQUIRE(add_char_class_range<char>(cc, nts, 0x80, 0xBF, "tail")
		.has_value());
	ps(start, x + tail);
	grammar<char> g(nts, ps, start, cc);
	parser<char> p(g);
	CHECK(parses<char>(p, "a\x80"));
	CHECK(parses<char>(p, "\xFF\xBF"));
	CHECK(parses<char>(p, "\x7F\x80"));
	CHECK_FALSE(parses<char>(p, "\x1F\x80"));
	CHECK_FALSE(parses<char>(p, "a\x7F"));
	CHECK_FALSE(parses<char>(p, "a\xC0"));
}

TEST_CASE("a range with char16_t terminals is an error") {
	nonterminals<char, char16_t> nts;
	char_class_fns<char16_t> cc;
	auto r = add_char_class_range<char, char16_t>(cc, nts, 0x61, 0x7A);
	CHECK_FALSE(r.has_value());
	CHECK(report_error(r.report(), "needs char or char32_t", ""));
	CHECK(cc.ranges.empty());
}

TEST_CASE("a reversed range, a range above U+10FFFF, a surrogate end and a used name are errors") {
	nonterminals<char, char32_t> nts;
	auto cc = predefined_char_classes<char, char32_t>({ "digit" }, nts);
	auto rev = add_char_class_range<char, char32_t>(cc, nts, 0x42, 0x41);
	CHECK(report_error(rev.report(), "ends before it starts", "U+0042"));
	auto high = add_char_class_range<char, char32_t>(cc, nts, 0x0,
		0x110000);
	CHECK(report_error(high.report(), "above the terminal type",
		"U+110000"));
	auto twice = add_char_class_range<char, char32_t>(cc, nts, 0x30, 0x39,
		"digit");
	CHECK(report_error(twice.report(), "used twice", "digit"));
	auto low_surrogate = add_char_class_range<char, char32_t>(cc, nts,
		0xD800, 0xE000);
	CHECK(report_error(low_surrogate.report(), "not one Unicode scalar",
		"U+D800"));
	auto high_surrogate = add_char_class_range<char, char32_t>(cc, nts,
		0x41, 0xDFFF);
	CHECK(report_error(high_surrogate.report(), "not one Unicode scalar",
		"U+DFFF"));
	CHECK(cc.ranges.empty());
	// a range over the surrogates is legal, only an end is not
	CHECK(add_char_class_range<char, char32_t>(cc, nts, 0xD7FF, 0xE000)
		.has_value());
	auto a = add_char_class_range<char, char32_t>(cc, nts, 0x61, 0x7A);
	auto b = add_char_class_range<char, char32_t>(cc, nts, 0x61, 0x7A);
	REQUIRE(a.has_value());
	REQUIRE(b.has_value());
	CHECK(*a == *b);
	auto other = add_char_class_range<char, char32_t>(cc, nts, 0x61, 0x7B,
		"__E_range_0061_007A");
	CHECK(report_error(other.report(), "used twice",
		"__E_range_0061_007A"));
}

TEST_CASE("a range survives a move and a copy of its classes") {
	range_parts R = make_range_parts();
	auto g1 = make_range_grammar(R, R.cc);
	grammar<char, char32_t> g2(std::move(g1));
	check_range_grammar(g2);
	auto g3 = make_range_grammar(R,
		grammar_inspector<char, char32_t>(g2).cc_fns());
	check_range_bounds(grammar_inspector<char, char32_t>(g3).cc_fns(),
		*R.nts, "high", 0x1F600, 0x10FFFF);
	check_range_grammar(g3);
}

TEST_CASE("a range is no derived class and survives the scanner off and on") {
	range_parts R = make_range_parts();
	auto g = make_range_grammar(R, R.cc);
	grammar_inspector<char, char32_t> gi(g);
	const size_t high = R.nts->get("high");
	CHECK(gi.cc_fns().is_derived(R.nts->get("wrap")));
	CHECK_FALSE(gi.cc_fns().is_derived(high));
	check_range_grammar(g);
	g.derive_char_classes(false);
	CHECK(gi.cc_fns().is_range(high));
	check_range_grammar(g);
	g.derive_char_classes(true);
	CHECK(gi.cc_fns().is_range(high));
	CHECK_FALSE(gi.cc_fns().is_derived(high));
	check_range_grammar(g);
}

static string option_text(options_repository& repo, string_view name) {
	auto t = repo.get_text(name);
	REQUIRE(t.has_value());
	return t.value();
}

TEST_CASE("code_point_text gives at least four uppercase hex digits") {
	CHECK(idni::detail::code_point_text(0x41) == "U+0041");
	CHECK(idni::detail::code_point_text(0xE9) == "U+00E9");
	CHECK(idni::detail::code_point_text(0x1F600) == "U+1F600");
	CHECK(idni::detail::code_point_text(0) == "U+0000");
	CHECK(idni::detail::code_point_text(0x10FFFF) == "U+10FFFF");
	CHECK(idni::detail::code_point_text(0xFFFFFFFF) == "U+FFFFFFFF");
}

TEST_CASE("byte_text gives at least two uppercase hex digits") {
	CHECK(idni::detail::byte_text(0) == "0x00");
	CHECK(idni::detail::byte_text(0xbf) == "0xBF");
	CHECK(idni::detail::byte_text(0x100) == "0x100");
	CHECK(idni::detail::byte_from_text("0xbF") == 0xBFu);
	CHECK_FALSE(idni::detail::byte_from_text("0x8").has_value());
	CHECK_FALSE(idni::detail::byte_from_text("0x100").has_value());
	CHECK_FALSE(idni::detail::byte_from_text("U+80").has_value());
	CHECK_FALSE(idni::detail::byte_from_text("0xG0").has_value());
}

TEST_CASE("the char-classes option keeps the bounds of a range") {
	options_repository repo;
	options_scope scope(repo);
	range_parts R = make_range_parts();
	const string text = "U+0000..U+0041 as low, "
		"U+00E0..U+00E5 as __E_range_00E0_00E5, "
		"U+1F600..U+10FFFF as high";
	{
		auto g = make_range_grammar(R, R.cc);
		REQUIRE(g.bind_options().has_value());
		CHECK(option_text(repo, "char-classes") == text);
		REQUIRE(repo.set_text("char-classes", text).has_value());
		check_range_grammar(g);
		CHECK(repo.set_text("char-classes", "U+0042..U+0041 as low")
			.has_error());
		CHECK(repo.set_text("char-classes", "U+00G0..U+0041 as low")
			.has_error());
		CHECK(repo.set_text("char-classes", "U+D800..U+DFFF as low")
			.has_error());
		CHECK(repo.set_text("char-classes", "U+0000..U+0041 as")
			.has_error());
		// a byte end is only for char terminals
		CHECK(repo.set_text("char-classes", "0x00..0x41 as low")
			.has_error());
		// only a list value can keep the space after an empty name
		CHECK(repo.set("char-classes", option_value(
			option_list{ "U+0000..U+0041 as " })).has_error());
		CHECK(option_text(repo, "char-classes") == text);
		g.unbind_options();
	}
	// the stored value carries the ranges into a grammar without them
	auto g = make_range_grammar(R,
		predefined_char_classes<char, char32_t>({}, *R.nts));
	REQUIRE(g.bind_options().has_value());
	CHECK(option_text(repo, "char-classes") == text);
	check_range_grammar(g);
	REQUIRE(repo.set_text("char-classes", text + ", U+0030..U+0039")
		.has_value());
	CHECK(grammar_inspector<char, char32_t>(g).cc_fns().is_range(
		R.nts->get("__E_range_0030_0039")));
	g.unbind_options();
}

TEST_CASE("the char-classes option keeps a byte range of char terminals") {
	options_repository repo;
	options_scope scope(repo);
	auto nts = make_shared<nonterminals<char>>();
	auto cc = predefined_char_classes<char>({}, *nts);
	REQUIRE(add_char_class_range<char>(cc, *nts, 0x61, 0x7A, "lower")
		.has_value());
	REQUIRE(add_char_class_range<char>(cc, *nts, 0x80, 0xBF).has_value());
	prods<char> ps, start((*nts)("start")), lower((*nts)("lower")),
		tail((*nts)("__E_range_x80_xBF"));
	ps(start, lower + tail);
	const string text = "U+0061..U+007A as lower, "
		"0x80..0xBF as __E_range_x80_xBF";
	auto check = [](grammar<char>& g) {
		parser<char> p(g);
		CHECK(parses<char>(p, "a\x80"));
		CHECK(parses<char>(p, "z\xBF"));
		CHECK_FALSE(parses<char>(p, "a\x7F"));
		CHECK_FALSE(parses<char>(p, "a\xC0"));
	};
	{
		grammar<char> g(nts, ps, start, cc);
		REQUIRE(g.bind_options().has_value());
		CHECK(option_text(repo, "char-classes") == text);
		REQUIRE(repo.set_text("char-classes", text).has_value());
		check(g);
		// a U+ end above U+007F names a code point, not a byte
		for (const char* bad : { "U+0080..U+00BF as x",
			"U+0061..U+00E9 as x", "0x61..U+007A as x",
			"U+0061..0x7A as x", "0x80..0xBG as x", "0x8..0xBF as x",
			"0xBF..0x80 as x", "0x80..0xBF as" })
		{
			CAPTURE(bad);
			CHECK(repo.set_text("char-classes", bad).has_error());
		}
		CHECK(option_text(repo, "char-classes") == text);
		g.unbind_options();
	}
	// the stored value carries the ranges into a grammar without them
	grammar<char> g(nts, ps, start, predefined_char_classes<char>({}, *nts));
	REQUIRE(g.bind_options().has_value());
	CHECK(option_text(repo, "char-classes") == text);
	const auto& got = grammar_inspector<char, char>(g).cc_fns();
	const size_t t = nts->get("__E_range_x80_xBF");
	REQUIRE(got.is_range(t));
	CHECK(got.ranges.at(t) == pair<char, char>{ '\x80', '\xBF' });
	check(g);
	REQUIRE(repo.set_text("char-classes", text
		+ ", 0x20..0xFF, 0x20..0x7E as print").has_value());
	CHECK(got.is_range(nts->get("__E_range_x20_xFF")));
	CHECK(got.is_range(nts->get("print")));
	CHECK(got.ranges.at(nts->get("__E_range_x20_xFF"))
		== pair<char, char>{ '\x20', '\xFF' });
	g.unbind_options();
}

// The header of the parser of the range grammar.
static string generate_range_parser_text() {
	namespace fs = std::filesystem;
	range_parts R = make_range_parts();
	auto g = make_range_grammar(R, R.cc);
	parser_gen_options gopt;
	gopt.output_dir = fs::temp_directory_path().string() + "/";
	gopt.output = "range_test_parser.generated.h";
	gopt.name = "range_test_parser";
	gopt.utf8 = true;
	REQUIRE(generate_parser_cpp<char, char32_t>("range_test.tgf", g, gopt)
		.has_value());
	ifstream in(gopt.output_dir + gopt.output);
	REQUIRE(in.is_open());
	ostringstream ss;
	ss << in.rdbuf();
	in.close();
	fs::remove(gopt.output_dir + gopt.output);
	return ss.str();
}

TEST_CASE("the generated parser writes the bounds of each range") {
	const string text = generate_range_parser_text();
	CHECK(text.find("static_cast<terminal_type>(0x1f600), "
		"static_cast<terminal_type>(0x10ffff)") != string::npos);
	CHECK(text == read_source(
		"tests/fixtures/range_test_parser.generated.h"));
}

TEST_CASE("the generated parser of a range grammar takes the same text") {
	check_range_cases(range_test_parser::instance());
	auto& cc = grammar_inspector<char, char32_t>(
		range_test_parser_data::grammar()).cc_fns();
	check_range_bounds(cc, range_test_parser_data::nts(), "high",
		0x1F600, 0x10FFFF);
}

TEST_CASE("the generated parser of the XID fixture is up to date") {
	namespace fs = std::filesystem;
	loaded32 L = load_tgf32(read_source("tests/fixtures/xid.tgf"));
	REQUIRE(L.g.has_value());
	parser_gen_options gopt;
	gopt.output_dir = fs::temp_directory_path().string() + "/";
	gopt.output = "xid_test_parser.generated.h";
	gopt.name = "xid_test_parser";
	gopt.utf8 = true;
	REQUIRE(generate_parser_cpp<char, char32_t>("xid.tgf", *L.g, gopt)
		.has_value());
	ifstream in(gopt.output_dir + gopt.output);
	REQUIRE(in.is_open());
	ostringstream ss;
	ss << in.rdbuf();
	in.close();
	fs::remove(gopt.output_dir + gopt.output);
	const string text = ss.str();
	CHECK(text.find("\"unicode_xid_start\"") != string::npos);
	CHECK(text.find("\"unicode_xid_continue\"") != string::npos);
	CHECK(text == read_source(
		"tests/fixtures/xid_test_parser.generated.h"));
}

TEST_CASE("the generated parser takes the XID identifiers") {
	check_xid_cases(xid_test_parser::instance());
}

#endif // PROJECT_SOURCE_DIR

// The kind table copies the class maps, so both must agree on every
// nonterminal, also past the end of the table.
template <typename T>
static void check_nt_kinds(const grammar<char, T>& g) {
	const auto& cc = grammar_inspector<char, T>(g).cc_fns();
	for (size_t n = 0; n != g.get_nts().size() + 2; ++n) {
		const auto k = static_cast<uint8_t>(
			(cc.is_fn(n) ? g.cc_kind : 0)
			| (cc.is_lookahead_fn(n) ? g.lookahead_kind : 0)
			| (cc.is_eof_fn(n) ? g.eof_kind : 0));
		INFO("nonterminal ", n);
		CHECK(g.nt_kinds(n) == k);
		CHECK(g.is_cc_fn(n) == cc.is_fn(n));
		CHECK(g.is_lookahead_fn(n) == cc.is_lookahead_fn(n));
	}
}

TEST_SUITE("nonterminal kinds") {
	static const std::string kinds_grammar =
		"@use char class digit, eof.\n"
		"@variants va: g; vb: h.\n"
		"start => A >'x' 'x' eof | B eof.\n"
		"A => 'a'.\n"
		"A[g] => \"bb\".\n"
		"B => digit.\n"
		"B[h] => 'c'.\n";

	TEST_CASE("the kinds follow a guard change") {
		loaded L = load_tgf(kinds_grammar);
		REQUIRE(L.g.has_value());
		const size_t a = L.g->nt("A").n();
		check_nt_kinds(*L.g);
		L.g->productions_disable("g");
		check_nt_kinds(*L.g);
		CHECK(L.g->is_cc_fn(a));
		L.g->productions_enable("g");
		check_nt_kinds(*L.g);
		CHECK_FALSE(L.g->is_cc_fn(a));
		L.g->productions_disable("g");
		check_nt_kinds(*L.g);
		CHECK(L.g->is_cc_fn(a));
	}

	TEST_CASE("the kinds follow a variant change") {
		loaded L = load_tgf(kinds_grammar);
		REQUIRE(L.g.has_value());
		const size_t a = L.g->nt("A").n();
		REQUIRE_FALSE(L.g->set_variant("va").has_error());
		check_nt_kinds(*L.g);
		CHECK_FALSE(L.g->is_cc_fn(a));
		REQUIRE_FALSE(L.g->set_variant("vb").has_error());
		check_nt_kinds(*L.g);
		CHECK(L.g->is_cc_fn(a));
		REQUIRE_FALSE(L.g->set_variant("vb").has_error());
		check_nt_kinds(*L.g);
	}

	TEST_CASE("the kinds stay right after a runtime class production") {
		loaded L = load_tgf(kinds_grammar);
		REQUIRE(L.g.has_value());
		const size_t before = grammar_inspector<char, char>(*L.g).G().size();
		parser<char> p(*L.g);
		REQUIRE_FALSE(L.g->set_variant("vb").has_error());
		CHECK(p.parse("7", 1).found);
		CHECK(p.parse("ax", 2).found);
		CHECK_FALSE(p.parse("ay", 2).found);
		CHECK(grammar_inspector<char, char>(*L.g).G().size() > before);
		check_nt_kinds(*L.g);
		const size_t eof = L.g->nt("eof").n();
		CHECK(L.g->nt_kinds(eof) == (L.g->cc_kind | L.g->eof_kind));
		CHECK(L.g->is_eof_fn(eof));
	}

	TEST_CASE("the kinds mark a lookahead as a class") {
		loaded L = load_tgf(kinds_grammar);
		REQUIRE(L.g.has_value());
		check_nt_kinds(*L.g);
		const auto& cc = grammar_inspector<char, char>(*L.g).cc_fns();
		REQUIRE_FALSE(cc.lookaheads.empty());
		for (const auto& [n, k] : cc.lookaheads)
			CHECK(L.g->nt_kinds(n)
				== (L.g->cc_kind | L.g->lookahead_kind));
	}

	TEST_CASE("a grammar without derived classes keeps its kinds") {
		loaded L = load_tgf(kinds_grammar);
		REQUIRE(L.g.has_value());
		REQUIRE_FALSE(L.g->set_variant("vb").has_error());
		const size_t a = L.g->nt("A").n();
		L.g->derive_char_classes(false);
		check_nt_kinds(*L.g);
		CHECK_FALSE(L.g->is_cc_fn(a));
		L.g->derive_char_classes(true);
		check_nt_kinds(*L.g);
		CHECK(L.g->is_cc_fn(a));
	}
}

// Each predefined class, so a test of the range forms misses none.
static const vector<string> predefined_names = {
	"any", "ascii", "alnum", "alpha", "blank", "cntrl", "digit", "graph",
	"lower", "printable", "punct", "space", "upper", "xdigit",
	"unicode_alnum", "unicode_alpha", "unicode_blank", "unicode_cntrl",
	"unicode_digit", "unicode_graph", "unicode_lower", "unicode_printable",
	"unicode_punct", "unicode_space", "unicode_upper", "unicode_xdigit",
	"unicode_xid_start", "unicode_xid_continue" };

template <typename T>
static charclasses::code_ranges walk_class(const char_class_fn<T>& fn,
	char32_t top)
{
	charclasses::code_ranges r;
	for (char32_t c = 0; ; ++c) {
		if (fn(static_cast<T>(c))) {
			if (!r.empty() && r.back().second + 1 == c)
				r.back().second = c;
			else r.push_back({ c, c });
		}
		if (c == top) break;
	}
	return r;
}

template <typename T>
static void check_range_forms(const vector<char32_t>& tops) {
	nonterminals<char, T> nts;
	diagnostics::report rep;
	auto cc = predefined_char_classes<char, T>(predefined_names, nts, &rep);
	REQUIRE_FALSE(rep.has_error());
	for (const string& name : predefined_names) {
		const size_t nt = nts.get(name);
		REQUIRE(cc.range_forms.contains(nt));
		for (char32_t top : tops) {
			CAPTURE(name);
			CAPTURE(static_cast<uint32_t>(top));
			CHECK(cc.range_forms.at(nt)(top)
				== walk_class<T>(cc.fns.at(nt), top));
		}
	}
}

TEST_SUITE("range forms of the predefined classes") {
	TEST_CASE("each class of char gives the ranges of its predicate") {
		check_range_forms<char>({ 0x7F, 0xFF });
	}

	TEST_CASE("each class of char32_t gives the ranges of its predicate") {
		check_range_forms<char32_t>({ 0x10FFFF, 0x7F, 0x80, 0x3000,
			0x3041, 0x30FF });
	}

	TEST_CASE("eof has no range form") {
		nonterminals<char, char32_t> nts;
		auto cc = predefined_char_classes<char, char32_t>({ "eof" }, nts);
		CHECK(cc.is_fn(nts.get("eof")));
		CHECK_FALSE(cc.range_forms.contains(nts.get("eof")));
	}

	TEST_CASE("a renamed class has the range form of its source") {
		nonterminals<char, char32_t> nts;
		diagnostics::report rep;
		auto cc = predefined_char_classes<char, char32_t>({ "digit" },
			{ { "unicode_alpha", "letter" } }, nts, &rep);
		REQUIRE_FALSE(rep.has_error());
		const size_t letter = nts.get("letter");
		REQUIRE(cc.range_forms.contains(letter));
		CHECK_FALSE(cc.range_forms.contains(nts.get("unicode_alpha")));
		CHECK(cc.range_forms.at(letter)(0x10FFFF)
			== walk_class<char32_t>(cc.fns.at(letter), 0x10FFFF));
		CHECK(cc.range_forms.at(nts.get("digit"))(0x10FFFF)
			== charclasses::code_ranges{ { '0', '9' } });
	}

	TEST_CASE("a moved grammar keeps the range forms") {
		auto nts = make_shared<nonterminals<char, char32_t>>();
		auto cc = predefined_char_classes<char, char32_t>(
			{ "alpha", "any" }, *nts);
		prods<char, char32_t> start((*nts)("start")),
			alpha((*nts)("alpha"));
		prods<char, char32_t> ps;
		ps(start, alpha);
		grammar<char, char32_t> g(nts, ps, start, cc);
		grammar<char, char32_t> moved(std::move(g));
		const auto& forms =
			grammar_inspector<char, char32_t>(moved).cc_fns().range_forms;
		CHECK(forms.size() == 2);
		REQUIRE(forms.contains(nts->get("alpha")));
		CHECK(forms.at(nts->get("alpha"))(0x10FFFF)
			== charclasses::code_ranges{ { 'A', 'Z' }, { 'a', 'z' } });
	}
}
