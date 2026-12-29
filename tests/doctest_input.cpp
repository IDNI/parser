// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Tests for parser input/decoder pipelines (char, char32_t, bool, token)

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <filesystem>
#include <fstream>
#include <type_traits>

using namespace std;
using namespace idni;

// ---------------------------------------------------------------------------
// decoder functions (from old test_input.cpp)
// ---------------------------------------------------------------------------

static auto noconv = [](parser<char32_t, char32_t>::input& in) {
	auto x = in.cur();
	return in.next(), vector<char32_t>{ x };
};

static auto u8conv = [](parser<char, char32_t>::input& in) {
	vector<char32_t> r;
	utf8char s[4] = {0,0,0,0};
	char32_t ch;
	for (uint8_t p = 0; p != 3; ++p) {
		s[p] = static_cast<utf8char>(in.cur());
		if (!is_mb_codepoint(s[p], p))
			return peek_codepoint(s, p+1, ch), in.next(), r = {ch};
		if (!in.next()) return r;
	}
	return in.next(), r;
};

static auto bconv = [](parser<char, bool>::input& in) {
	vector<bool> r;
	for (int i = 7; i >= 0; --i) r.push_back(in.cur() & (1 << i));
	return in.next(), r;
};

static auto b32conv = [](parser<char32_t, bool>::input& in) {
	vector<bool> r;
	for (int i = 31; i >= 0; --i) r.push_back(in.cur() & (1 << i));
	return in.next(), r;
};

template<typename S>
struct token {
	enum type { NONE, WS, GREETINGS, ADDRESS, GREEK, PUNCT } ttype{ NONE };
	vector<string> tnames = {
		"NONE", "WS", "GREETINGS", "ADDRESS", "GREEK", "PUNCT"
	};
	basic_string<S> value{};
	string to_str() const {
		if (value.empty()) return {};
		stringstream ss;
		ss << tnames[ttype] << "("<< to_std_string(value) <<")";
		return ss.str();
	}
	bool operator==(const token& t) const {
		return ttype == t.ttype && value == t.value;
	}
};

template <typename S>
vector<token<S>> tokenize_(typename parser<S, token<S>>::input& in) {
	using token_t = token<S>;
	// τ must tokenize as a word, so the Unicode classes decide.
	using namespace idni::charclasses::unicode;
	vector<token_t> r{ {} };
	token_t& t = r.back();
	S ch = in.cur();
	t.value = { ch };
	if (ispunct(ch)) t.ttype = token_t::PUNCT, in.next();
	else if (isspace(ch)) {
		t.ttype = token_t::WS;
		while (in.next() && isspace(ch = in.cur())) t.value += ch;
	} else if (isalnum(ch)) {
		while (in.next() && isalnum(ch = in.cur())) t.value += ch;
		if (t.value == from_cstr<S>("Hello")
		 || t.value == from_cstr<S>("Hi")) t.ttype = token_t::GREETINGS;
		else if (t.value == from_cstr<S>("World"))
					t.ttype = token_t::ADDRESS;
		else if (t.value == from_cstr<S>("τ")) t.ttype = token_t::GREEK;
	} else in.next();
	return r;
};

static auto tokenize = [](typename parser<char, token<char>>::input& in) {
	return tokenize_<char>(in);
};

static auto tokenize32 = [](
	typename parser<char32_t, token<char32_t>>::input& in)
{
	return tokenize_<char32_t>(in);
};

// ---------------------------------------------------------------------------
// helper: collect terminals from an input into a vector
// ---------------------------------------------------------------------------

template <typename C, typename T = C>
static vector<T> collect_terminals(const basic_string<C>& src,
	typename parser<C, T>::decoder_type decoder = nullptr,
	bool stream = false)
{
	using input_t = typename parser<C, T>::input;
	cout << "\"" << to_std_string(src) << "\"" << endl;
	vector<T> result;
	basic_stringstream<C> is(src);
	auto in = [&]() {
		if (stream) return input_t(is, 0, decoder);
		return input_t(src.c_str(), src.size(), 0, decoder);
	}();
	size_t counter = 0;
	auto terminal_out = [&counter](T c) {
		size_t n = counter++;
		if constexpr (is_same_v<T, bool>) {
			if (n % 4 == 0) cout << " ";
			if constexpr (is_same_v<C, char>) {
				if (n % 8  == 0) cout << "\n";
			}
			if constexpr (is_same_v<C, char32_t>) {
				if (n %  8 == 0) cout << " ";
				if (n % 32 == 0) cout << "\n";
			}
			cout << (c ? "1" : "0");
		} else if (n) cout << " ";
		if constexpr (is_same_v<T, char32_t>)
			cout << "'" << to_std_string(c) << "'";
		if constexpr (is_same_v<T, char>)
			cout << "'" << string{ c } << "'";
		if constexpr (is_same_v<T, token<C>>)
			cout << c.to_str();
		return c;
	};
	 while (!in.teof()) {
		result.push_back(terminal_out(in.tcur()));
		in.tnext();
	}
	return result;
}

// ---------------------------------------------------------------------------
// TEST SUITE: char input & terminals
// ---------------------------------------------------------------------------

TEST_SUITE("input: char") {

	TEST_CASE("empty") {
		auto r = collect_terminals<char>("");
		CHECK(r.empty());
	}

	TEST_CASE("empty (stream)") {
		auto r = collect_terminals<char>("", nullptr, true);
		CHECK(r.empty());
	}

	TEST_CASE("single char") {
		auto r = collect_terminals<char>("a");
		REQUIRE(r.size() == 1u);
		CHECK(r[0] == 'a');
	}

	TEST_CASE("single char (stream)") {
		auto r = collect_terminals<char>("a", nullptr, true);
		REQUIRE(r.size() == 1u);
		CHECK(r[0] == 'a');
	}

	TEST_CASE("Hello τ World!") {
		auto r = collect_terminals<char>("Hello τ World!");
		// τ is 2 bytes in UTF-8 (0xCF 0x84), so 15 char terminals.
		std::string actual(r.begin(), r.end());
		CHECK(actual == "Hello τ World!");
	}

	TEST_CASE("Hello τ World! (stream)") {
		auto r = collect_terminals<char>("Hello τ World!", nullptr, true);
		std::string actual(r.begin(), r.end());
		CHECK(actual == "Hello τ World!");
	}

	TEST_CASE("tavail of each source is true at a byte 0xFF and false "
		"at the end")
	{
		const std::string src("a\xff" "b", 3);
		std::istringstream is(src);
		parser<char>::input s(is);
		parser<char>::input m(src.c_str(), src.size());
		for (auto* in : { &s, &m }) {
			CHECK(in->tavail(1));
			CHECK(in->tat(1) == '\xff');
			CHECK(in->tavail(2));
			CHECK_FALSE(in->tavail(3));
		}
		CHECK(s.tcur() == 'a');
		CHECK(s.tnext());
		CHECK(s.tcur() == '\xff');
		CHECK(s.tnext());
		CHECK(s.tcur() == 'b');
		CHECK(s.tnext());
		CHECK(s.teof());
		// only a stream with no decoder reads its bytes in tavail
		std::istringstream is2(src);
		parser<char, char32_t>::input w(is2);
		CHECK(w.tavail(1));
		CHECK(w.tavail(2));
		CHECK_FALSE(w.tavail(3));
	}

	TEST_CASE("tavail of a stringbuf stream is false past the end") {
		// a stringbuf refuses a seek past its end and does not move
		std::stringbuf buf(std::string("ab"));
		std::istream is(&buf);
		parser<char, char32_t>::input w(is);
		CHECK(w.tavail(1));
		CHECK_FALSE(w.tavail(2));
		for (size_t p : { size_t{ 3 }, size_t{ 4 }, size_t{ 100 } }) {
			CAPTURE(p);
			CHECK_FALSE(w.tavail(p));
		}
		CHECK(w.tavail(0));
		CHECK(buf.sgetc() == 'a');
	}

	TEST_CASE("at of a stream reads a byte 0xFF and keeps the read position")
	{
		const std::string src("a\xff" "b", 3);
		std::istringstream is(src);
		parser<char>::input s(is);
		CHECK(s.at(2) == 'b');
		CHECK(s.at(1) == '\xff');
		CHECK(s.tcur() == 'a');
		CHECK(s.tnext());
		CHECK(s.tcur() == '\xff');
		CHECK(s.tnext());
		CHECK(s.tcur() == 'b');
		CHECK(s.tnext());
		CHECK(s.teof());
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: char32_t input & terminals
// ---------------------------------------------------------------------------

TEST_SUITE("input: char32_t") {

	TEST_CASE("empty") {
		auto r = collect_terminals<char32_t>(U"");
		CHECK(r.empty());
	}

	TEST_CASE("single char32_t") {
		auto r = collect_terminals<char32_t>(U"τ");
		REQUIRE(r.size() == 1u);
		CHECK(r[0] == U'τ');
	}

	TEST_CASE("Hello τ World!") {
		auto r = collect_terminals<char32_t>(U"Hello τ World!");
		std::u32string actual(r.begin(), r.end());
		CHECK(actual == U"Hello τ World!");
	}

	TEST_CASE("Hello τ World! with noconv decoder") {
		auto r = collect_terminals<char32_t, char32_t>(
			U"Hello τ World!", noconv);
		std::u32string actual(r.begin(), r.end());
		CHECK(actual == U"Hello τ World!");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: char -> char32_t (UTF-8 decode)
// ---------------------------------------------------------------------------

TEST_SUITE("input: utf8 decode (char -> char32_t)") {

	TEST_CASE("empty") {
		auto r = collect_terminals<char, char32_t>("", u8conv);
		CHECK(r.empty());
	}

	TEST_CASE("ASCII") {
		auto r = collect_terminals<char, char32_t>("Hello", u8conv);
		REQUIRE(r.size() == 5u);
		CHECK(r[0] == U'H');
		CHECK(r[1] == U'e');
		CHECK(r[2] == U'l');
		CHECK(r[3] == U'l');
		CHECK(r[4] == U'o');
	}

	TEST_CASE("Greek τ") {
		auto r = collect_terminals<char, char32_t>("τ", u8conv);
		REQUIRE(r.size() == 1u);
		CHECK(r[0] == U'τ');
	}

	TEST_CASE("mixed") {
		auto r = collect_terminals<char, char32_t>(
			"Hello τ World!", u8conv);
		std::u32string actual(r.begin(), r.end());
		CHECK(actual == U"Hello τ World!");
	}

	TEST_CASE("stream mode") {
		auto r = collect_terminals<char, char32_t>(
			"Hi τ!", u8conv, true);
		std::u32string actual(r.begin(), r.end());
		CHECK(actual == U"Hi τ!");
	}

	TEST_CASE("a long stream keeps every terminal while its buffer grows") {
		using input_t = parser<char, char32_t>::input;
		std::string src;
		for (size_t i = 0; i != 3000; ++i) src += i % 2 ? "a" : "τ";
		std::stringstream is(src);
		input_t in(is, 0, u8conv);
		std::u32string got;
		while (!in.teof()) got.push_back(in.tcur()), in.tnext();
		REQUIRE(got.size() == 3000u);
		for (size_t i = 0; i != got.size(); ++i)
			if (got[i] != (i % 2 ? U'a' : U'τ')) FAIL("at " << i);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: char -> bool (binarize)
// ---------------------------------------------------------------------------

TEST_SUITE("input: binarize (char -> bool)") {

	// bconv emits bits MSB-first; r[0] is the most significant bit.
	TEST_CASE("single byte") {
		auto r = collect_terminals<char, bool>("A", bconv);
		// 'A' = 0x41 = 0b01000001
		const std::vector<bool> expected{
			false, true, false, false, false, false, false, true };
		CHECK(r == expected);
	}

	TEST_CASE("stream mode") {
		auto r = collect_terminals<char, bool>("AB", bconv, true);
		// 'A' = 0b01000001, 'B' = 0b01000010
		const std::vector<bool> expected{
			false, true, false, false, false, false, false, true,
			false, true, false, false, false, false, true,  false };
		CHECK(r == expected);
	}

	TEST_CASE("a true bit is no invalid input") {
		const std::string src = "\xff";
		parser<char, bool>::input in(src.c_str(), src.size(), 0, bconv);
		while (!in.teof()) in.tnext();
		CHECK(in.invalid_tpos() == SIZE_MAX);
	}

	TEST_CASE("a byte 0xFF from a char decoder is no invalid input") {
		auto pass = [](parser<char>::input& in) {
			auto x = in.cur();
			return in.next(), vector<char>{ x };
		};
		nonterminals<char> nts;
		auto start = nts("start");
		prods<char> ps, a('a'), b('b');
		ps(start, a + b);
		grammar<char> g(nts, ps, start, {});
		parser<char>::options o;
		o.codec.decode = pass;
		parser<char> p(g, o);
		const std::string src = "a\xff";
		auto r = p.parse(src.c_str(), src.size());
		REQUIRE_FALSE(r.found);
		CHECK(r.parse_error.loc == 1);
		CHECK_FALSE(r.parse_error.invalid_input);
		const std::string msg = r.parse_error.to_str(
			parser<char>::error::info_lvl::INFO_BASIC);
		CHECK(msg.find("UTF-8") == std::string::npos);
	}

	TEST_CASE("a parser with bool terminals builds, and its input gives the "
		"bits as a vector of bool")
	{
		nonterminals<char, bool> nts;
		auto start = nts("start");
		prods<char, bool> ps, s(start), one(lit<char, bool>(true)),
			zero(lit<char, bool>(false));
		ps(start, (one | zero) + s | one | zero);
		grammar<char, bool> g(nts, ps, start, {});
		parser<char, bool>::options o;
		o.codec.decode = bconv;
		parser<char, bool> p(g, o);
		const std::string src = "A";
		parser<char, bool>::input in(src.c_str(), src.size(), 0, bconv);
		while (!in.teof()) in.tnext();
		// 'A' = 0x41 = 0b01000001
		const std::vector<bool> expected{
			false, true, false, false, false, false, false, true };
		CHECK(in.get_terminals(0, 8) == expected);
	}

	TEST_CASE("a bit string parses with bool terminals") {
		nonterminals<char, bool> nts;
		auto start = nts("start");
		auto bit = nts("bit");
		prods<char, bool> ps, s(start), b(bit),
			one(lit<char, bool>(true)), zero(lit<char, bool>(false));
		ps(start, b + s | b);
		ps(bit, one | zero);
		grammar<char, bool> g(nts, ps, start, {});
		parser<char, bool>::options o;
		o.codec.decode = bconv;
		parser<char, bool> p(g, o);
		const std::string src = "\xa5";
		auto r = p.parse(src.c_str(), src.size());
		REQUIRE(r.found);
		const std::vector<bool> expected{
			true, false, true, false, false, true, false, true };
		CHECK(r.get_terminals() == expected);
		// the text of a tree writes each bit as U+0000 or U+0001
		CHECK(parser<char, bool>::tree::get(r.get_tree2()).get_terminals()
			== std::string("\1\0\1\0\0\1\0\1", 8));
	}

	TEST_CASE("a parse error on a true bit is no invalid input") {
		nonterminals<char, bool> nts;
		auto start = nts("start");
		prods<char, bool> ps, s(start), zero(lit<char, bool>(false));
		ps(start, zero + s | zero);
		grammar<char, bool> g(nts, ps, start, {});
		parser<char, bool>::options o;
		o.codec.decode = bconv;
		parser<char, bool> p(g, o);
		const std::string src = "\x80";
		auto r = p.parse(src.c_str(), src.size());
		REQUIRE_FALSE(r.found);
		CHECK(r.parse_error.loc == 0);
		CHECK_FALSE(r.parse_error.invalid_input);
		const std::string msg = r.parse_error.to_str(
			parser<char, bool>::error::info_lvl::INFO_BASIC);
		CHECK(msg.find("UTF-8") == std::string::npos);
	}

	TEST_CASE("the error context of a bool parser shows the bits as 1 and 0") {
		nonterminals<char, bool> nts;
		auto start = nts("start");
		prods<char, bool> ps, s(start), zero(lit<char, bool>(false));
		ps(start, zero + s | zero);
		grammar<char, bool> g(nts, ps, start, {});
		parser<char, bool>::options o;
		o.codec.decode = bconv;
		parser<char, bool> p(g, o);
		const std::string src = "\x20";
		auto r = p.parse(src.c_str(), src.size());
		REQUIRE_FALSE(r.found);
		CHECK(r.parse_error.to_str(
			parser<char, bool>::error::info_lvl::INFO_BASIC)
			== "Syntax Error: Unexpected end of file at 1:3 (3): 001");
	}

	TEST_CASE("prods with bool terminals: a string literal and a bool value") {
		using bool_prods = prods<char, bool>;
		const bool_prods from_literal("abc");
		REQUIRE(from_literal.size() == 1);
		CHECK(from_literal[0].second.begin()->begin()->size() == 3);
		CHECK(from_literal[0] == bool_prods(std::string("abc"))[0]);
		const bool_prods from_true(true), from_false(false);
		REQUIRE(from_true.size() == 1);
		CHECK(from_true.to_lit() == lit<char, bool>(true));
		CHECK(from_false.to_lit() == lit<char, bool>(false));
		CHECK(from_true.to_lit() != from_false.to_lit());
		char buf[] = "abc";
		CHECK(bool_prods(buf)[0] == from_literal[0]);
		CHECK(std::is_constructible_v<bool_prods, char*>);
		CHECK_FALSE(std::is_constructible_v<bool_prods, const int*>);
		CHECK_FALSE(std::is_constructible_v<bool_prods, std::nullptr_t>);
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: char32_t -> bool (binarize)
// ---------------------------------------------------------------------------

TEST_SUITE("input: binarize32 (char32_t -> bool)") {

	// b32conv emits 32 bits MSB-first; r[0] is bit 31, r[31] is bit 0.
	// Helper: build the expected 32-bit MSB-first pattern from a value.
	auto bits32 = [](uint32_t v) {
		std::vector<bool> r;
		r.reserve(32);
		for (int i = 31; i >= 0; --i) r.push_back((v >> i) & 1u);
		return r;
	};

	TEST_CASE("single char32_t") {
		auto r = collect_terminals<char32_t, bool>(U"A", b32conv);
		// U'A' = 0x00000041
		CHECK(r == bits32(0x00000041));
	}

	TEST_CASE("Greek char32_t") {
		auto r = collect_terminals<char32_t, bool>(U"τ", b32conv);
		// U'τ' = U+03C4 = 0x000003C4
		CHECK(r == bits32(0x000003C4));
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: char -> token<char> (tokenize)
// ---------------------------------------------------------------------------

TEST_SUITE("input: tokenize (char -> token<char>)") {

	TEST_CASE("empty") {
		auto r = collect_terminals<char, token<char>>("", tokenize);
		CHECK(r.empty());
	}

	TEST_CASE("Hello τ World!") {
		auto r = collect_terminals<char, token<char>>(
			"Hello τ World!", tokenize);
		// τ is 2 bytes in UTF-8 at char level (0xCF 0x84); neither byte
		// is alnum/space/punct in the default C locale, so each falls
		// through to a NONE token of width 1. Final sequence:
		//   GREETINGS("Hello"), WS, NONE, NONE, WS, ADDRESS("World"),
		//   PUNCT("!")
		REQUIRE(r.size() == 7u);
		CHECK(r[0].ttype == token<char>::GREETINGS);
		CHECK(r[0].value == "Hello");
		CHECK(r[1].ttype == token<char>::WS);
		CHECK(r[2].ttype == token<char>::NONE);
		CHECK(r[3].ttype == token<char>::NONE);
		CHECK(r[4].ttype == token<char>::WS);
		CHECK(r[5].ttype == token<char>::ADDRESS);
		CHECK(r[5].value == "World");
		CHECK(r[6].ttype == token<char>::PUNCT);
		CHECK(r[6].value == "!");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: char32_t -> token<char32_t> (tokenize32)
// ---------------------------------------------------------------------------

TEST_SUITE("input: tokenize32 (char32_t -> token<char32_t>)") {

	TEST_CASE("Hello τ World!") {
		auto r = collect_terminals<char32_t, token<char32_t>>(
			U"Hello τ World!", tokenize32);
		REQUIRE(r.size() == 6u);
		CHECK(r[0].ttype == token<char32_t>::GREETINGS);
		CHECK(r[0].value == U"Hello");
		CHECK(r[1].ttype == token<char32_t>::WS);
		CHECK(r[1].value == U" ");
		CHECK(r[2].ttype == token<char32_t>::GREEK);
		CHECK(r[2].value == U"τ");
		CHECK(r[3].ttype == token<char32_t>::WS);
		CHECK(r[3].value == U" ");
		CHECK(r[4].ttype == token<char32_t>::ADDRESS);
		CHECK(r[4].value == U"World");
		CHECK(r[5].ttype == token<char32_t>::PUNCT);
		CHECK(r[5].value == U"!");
	}
}

// ---------------------------------------------------------------------------
// TEST SUITE: file input through a memory map
// ---------------------------------------------------------------------------

// True when the report holds an io_error node.
static bool report_has_io_error(const diagnostics::report& r) {
	for (const auto& n : r.nodes())
		if (n.tag == diagnostics::code::io_error) return true;
	return false;
}

// The single rule grammar start => 'a'.
static prods<char> file_input_prods(nonterminals<char>& nts) {
	auto start = nts("start");
	prods<char> ps, a('a');
	ps(start, a);
	return ps;
}

// Owns the symbol table, the grammar and the parser, because the grammar
// and the parser hold references to the objects before them.
struct file_input_parser {
	nonterminals<char> nts;
	grammar<char> g;
	parser<char> p;
	file_input_parser()
		: nts(), g(nts, file_input_prods(nts), nts("start"), {}, {}),
		  p(g) {}
};

TEST_SUITE("input: file map") {

	TEST_CASE("a file with content parses through the map") {
		auto path = filesystem::temp_directory_path()
			/ "tau_input_content.txt";
		{ ofstream os(path, ios::binary); os << "a"; }
		{
			file_input_parser f;
			auto r = f.p.parse(path.string());
			CHECK(r.found);
			CHECK(!report_has_io_error(r.report()));
		}
		// The result holds the mapping, so remove after its scope closes.
		filesystem::remove(path);
	}

	TEST_CASE("a missing file keeps its io error in the report") {
		auto path = filesystem::temp_directory_path()
			/ "tau_input_missing.txt";
		filesystem::remove(path);
		file_input_parser f;
		auto r = f.p.parse(path.string());
		CHECK(!r.found);
		CHECK(report_has_io_error(r.report()));
	}

	TEST_CASE("an empty file is an empty input, not an io error") {
		auto path = filesystem::temp_directory_path()
			/ "tau_input_empty.txt";
		{ ofstream os(path, ios::binary); }
		{
			file_input_parser f;
			auto r = f.p.parse(path.string());
			CHECK(!r.found);
			CHECK(r.report().has_error());
			CHECK(!report_has_io_error(r.report()));
		}
		// The result holds the open file, so remove after its scope closes.
		filesystem::remove(path);
	}
}
