// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "format/xml/xml.h"
#include "format/xml/xml_options.h"
#include "format/iri/iri.h"
#include "parser_strings.h"
#include "utility/measure.h"
#include "utility/options.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#ifndef TAU_XML_RDF_MINI_FILE
#define TAU_XML_RDF_MINI_FILE ""
#endif

using namespace idni;
using namespace idni::format::xml;
using label = parser_strings::label;

using parse_traverser = idni::parser<char, char32_t>::tree::traverser;

template <typename T>
concept gives_values = requires { std::declval<T>().values(); };

// A range-for over a temporary traverser must not read a dead vector.
static_assert(!std::is_reference_v<
	decltype(std::declval<parse_traverser>().values())>);
static_assert(gives_values<const parse_traverser&>);
static_assert(!gives_values<const parse_traverser>);

static diagnostics::result<document> parsed(std::string_view text,
	read_options o = {})
{
	return read(text, o);
}

static void require_line_col(const diagnostics::report& rep) {
	REQUIRE(rep.has_error());
	CHECK(rep.error_attr(label::line) > 0);
	CHECK(rep.error_attr(label::col) > 0);
}

// The trees of the grammar before the parser chooses one of them.
static size_t parse_trees(std::string_view xml) {
	namespace d = xml_parser_data;
	static auto go = [] {
		auto o = d::grammar_options();
		o.auto_disambiguate = false;
		return o;
	}();
	static idni::grammar<char, char32_t> g(d::nts(), d::productions(),
		d::start_symbol(), d::char_classes(), go);
	static idni::parser<char, char32_t> p(g, d::make_parser_options());
	auto r = p.parse(xml.data(), xml.size());
	if (!r.found) return 0;
	return r.count_trees();
}

static std::string child_text(tref n) {
	for (tref c : tree::get(n).children()) return tree::get(c).get_string();
	return {};
}

static int64_t error_attr(const diagnostics::report& rep, auto l) {
	return rep.error_attr(l).value_or(-1);
}

static std::optional<size_t> warning_index(const diagnostics::report& rep,
	std::string_view msg)
{
	for (size_t i = 0; i < rep.nodes().size(); ++i)
		if (diagnostics::is_warning(rep.nodes()[i].tag)
				&& rep.format_message(i).find(msg) != std::string::npos)
			return i;
	return std::nullopt;
}

static const tree& root_element(const document& d);

// The text children of the root element, joined.
static std::string text_of(const document& d) {
	std::string t;
	for (tref c : root_element(d).children())
		if (tree::get(c).is(xml_parser::char_data)) t += tree::get(c).get_string();
	return t;
}

static std::string attr_of(const document& d, std::string_view name) {
	for (tref c : root_element(d).children())
		if (tree::get(c).is(xml_parser::attr) && tree::get(c).get_string() == name)
			return child_text(c);
	return "none";
}

static std::string doc(std::string_view decls, std::string_view body) {
	return "<!DOCTYPE r [" + std::string(decls) + "]>\n" + std::string(body);
}

// Ten entities: a0 is "lol", and each other one names the one before ten times.
static std::string laughs(std::string_view first, size_t levels = 10) {
	std::string d = "<!ENTITY a0 \"" + std::string(first) + "\">";
	for (size_t i = 1; i < levels; ++i) {
		d += "<!ENTITY a" + std::to_string(i) + " \"";
		for (int k = 0; k < 10; ++k) d += "&a" + std::to_string(i - 1) + ";";
		d += "\">";
	}
	return d;
}

static const tree& root_element(const document& d) {
	for (tref c : tree::get(d.root).children())
		if (tree::get(c).is(xml_parser::element))
			return tree::get(c);
	FAIL("no root element");
	std::abort();
}

TEST_SUITE("xml reader: slice 1") {
	TEST_CASE("empty element") {
		auto r = parsed("<root/>");
		REQUIRE(r.has_value());
		CHECK(root_element(r.value()).get_string() == "root");
	}

	TEST_CASE("mismatched end tag") {
		auto r = parsed("<a></b>");
		REQUIRE_FALSE(r.has_value());
		require_line_col(r.report());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_mismatched_tag);
	}

	TEST_CASE("duplicate attribute") {
		auto r = parsed("<a x=\"1\" x=\"2\"/>");
		REQUIRE_FALSE(r.has_value());
		require_line_col(r.report());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_duplicate_attribute);
	}

	TEST_CASE("invalid comment") {
		auto r = parsed("<r><!-- a--b --></r>");
		REQUIRE_FALSE(r.has_value());
		require_line_col(r.report());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_invalid_comment);
	}

	TEST_CASE("cdata close in text") {
		auto r = parsed("<t>]]></t>");
		REQUIRE_FALSE(r.has_value());
		require_line_col(r.report());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_cdata_end_in_text);
	}

	TEST_CASE("predefined entities in text") {
		auto r = parsed("<t>&lt;&amp;</t>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::char_data)
					&& tree::get(c).get_string() == "<&")
				ok = true;
		CHECK(ok);
	}

	TEST_CASE("numeric character reference") {
		auto r = parsed("<t>&#65;</t>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::char_data)
					&& tree::get(c).get_string() == "A")
				ok = true;
		CHECK(ok);
	}

	TEST_CASE("general entity expands in text") {
		auto r = parsed("<!DOCTYPE d [<!ENTITY e \"v\">]><t>&e;</t>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::char_data)
					&& tree::get(c).get_string() == "v")
				ok = true;
		CHECK(ok);
	}

	TEST_CASE("duplicate entity declaration") {
		const std::string xml =
			"<!DOCTYPE d [<!ENTITY e \"a\"><!ENTITY e \"b\">]><d>&e;</d>";
		auto r = parsed(xml);
		REQUIRE(r.has_value());
		CHECK_FALSE(r.report().has_error());
		const auto w = warning_index(r.report(),
			parser_strings::messages::xml_duplicate_entity);
		REQUIRE(w);
		CHECK(r.report().num_attr(*w, label::line) == 1);
		CHECK(r.report().num_attr(*w, label::col) == static_cast<int64_t>(
			xml.find("<!ENTITY", xml.find("<!ENTITY") + 1) + 1));
		CHECK(text_of(r.value()) == "a");
		for (tref c : tree::get(r.value().root).children())
			if (tree::get(c).is(xml_parser::doctype))
				CHECK(tree::get(c).children_size() == 1);
	}

	TEST_CASE("max depth") {
		auto r = parsed("<a><b><c/></b></a>", read_options{
			.max_depth = 2 });
		REQUIRE_FALSE(r.has_value());
		require_line_col(r.report());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_too_deep);
	}

	TEST_CASE("mixed content order") {
		auto r = parsed("<r>a<b/>c</r>");
		REQUIRE(r.has_value());
		std::vector<std::string> parts;
		for (tref c : root_element(r.value()).children()) {
			const tree& ch = tree::get(c);
			if (ch.is(xml_parser::char_data)) parts.push_back(ch.get_string());
			else if (ch.is(xml_parser::element))
				parts.push_back("+" + ch.get_string());
		}
		CHECK(parts == std::vector<std::string>{ "a", "+b", "c" });
	}

	TEST_CASE("non-ASCII name and text") {
		const std::string xml = "<é attr=\"ü\">ž</é>";
		auto r = parsed(xml);
		REQUIRE(r.has_value());
		const tree& el = root_element(r.value());
		CHECK(el.get_string() == "é");
		bool attr_ok = false, text_ok = false;
		for (tref c : el.children()) {
			const tree& ch = tree::get(c);
			if (ch.is(xml_parser::attr) && ch.get_string() == "attr") {
				for (tref v : ch.children())
					if (tree::get(v).get_string() == "ü")
						attr_ok = true;
			}
			if (ch.is(xml_parser::char_data) && ch.get_string() == "ž")
				text_ok = true;
		}
		CHECK(attr_ok);
		CHECK(text_ok);
	}

	TEST_CASE("name must not start with a digit") {
		auto r = parsed("<1/>");
		REQUIRE_FALSE(r.has_value());
		require_line_col(r.report());
	}

	TEST_CASE("name must not start with hyphen") {
		auto r = parsed("<-x/>");
		REQUIRE_FALSE(r.has_value());
		require_line_col(r.report());
	}

	TEST_CASE("comment before root element") {
		auto r = parsed("<!-- c --><root/>", { .keep_comments = true });
		REQUIRE(r.has_value());
		const tree& doc = tree::get(r.value().root);
		bool comment = false;
		for (tref c : doc.children())
			if (tree::get(c).is(xml_parser::comment))
				comment = true;
		CHECK(comment);
		CHECK(root_element(r.value()).get_string() == "root");
	}

	TEST_CASE("comment between xml declaration and doctype") {
		auto r = parsed(
			"<?xml version=\"1.0\"?><!-- c --><!DOCTYPE r><r/>",
			{ .keep_comments = true });
		REQUIRE(r.has_value());
		const tree& doc = tree::get(r.value().root);
		bool decl = false, comment = false, doctype = false;
		for (tref c : doc.children()) {
			const tree& ch = tree::get(c);
			if (ch.is(xml_parser::xml_decl)) decl = true;
			if (ch.is(xml_parser::comment)) comment = true;
			if (ch.is(xml_parser::doctype)) doctype = true;
		}
		CHECK(decl);
		CHECK(comment);
		CHECK(doctype);
	}

	TEST_CASE("rdf mini fixture") {
		// Simplified from the test data of OWL API (Apache-2.0).
		const std::string path = TAU_XML_RDF_MINI_FILE;
		REQUIRE_FALSE(path.empty());
		std::ifstream in(path, std::ios::binary);
		REQUIRE(in.good());
		std::ostringstream ss;
		ss << in.rdbuf();
		auto r = parsed(ss.str());
		REQUIRE(r.has_value());
		const tree& doc = tree::get(r.value().root);
		bool doctype = false, root = false;
		for (tref c : doc.children()) {
			const tree& ch = tree::get(c);
			if (ch.is(xml_parser::doctype)) doctype = true;
			if (ch.is(xml_parser::element) && ch.get_string() == "rdf:RDF")
				root = true;
		}
		CHECK(doctype);
		CHECK(root);
	}

	TEST_CASE("cdata allows greater-than") {
		auto r = parsed("<a><![CDATA[x>y]]></a>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::cdsect)
					&& tree::get(c).get_string() == "x>y")
				ok = true;
		CHECK(ok);
	}

	TEST_CASE("comment allows greater-than") {
		auto r = parsed("<a><!-- x > y --></a>", { .keep_comments = true });
		REQUIRE(r.has_value());
	}

	TEST_CASE("pi allows greater-than") {
		auto r = parsed("<?pi 1>2?><a/>", { .keep_comments = true });
		REQUIRE(r.has_value());
	}

	TEST_CASE("cdata close escaped in text") {
		auto r = parsed("<t>]]&gt;</t>");
		REQUIRE(r.has_value());
	}

	TEST_CASE("doctype SYSTEM requires space before keyword") {
		auto r = parsed("<!DOCTYPE a SYSTEM \"a.dtd\"><a/>");
		REQUIRE(r.has_value());
	}

	TEST_CASE("attribute eq allows space before equals") {
		auto r = parsed("<a b = \"1\"/>");
		REQUIRE(r.has_value());
	}

	TEST_CASE("single-quoted attribute value") {
		auto r = parsed("<a b='1'/>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::attr)) {
				for (tref v : tree::get(c).children())
					if (tree::get(v).get_string() == "1") ok = true;
			}
		CHECK(ok);
	}

	TEST_CASE("xml declaration encoding case insensitive utf-8") {
		auto r = parsed("<?xml version=\"1.0\" encoding=\"utf-8\"?><a/>");
		REQUIRE(r.has_value());
	}

	TEST_CASE("non utf-8 encoding in xml declaration") {
		auto r = parsed(
			"<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><a/>");
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_encoding_not_utf8);
	}

	TEST_CASE("pi target m is not xml declaration") {
		auto r = parsed("<?m x?><a/>");
		REQUIRE(r.has_value());
	}

	TEST_CASE("xml declaration not at document start") {
		auto r = parsed("<!--c--><?xml version=\"1.0\"?><a/>");
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::parse_error);
		require_line_col(r.report());
	}

	TEST_CASE("internal subset comment and apostrophe entity") {
		auto r = parsed(
			"<!DOCTYPE a [<!-- c --><!ENTITY e \"it's\">]><a/>");
		REQUIRE(r.has_value());
	}

	TEST_CASE("invalid decimal character reference") {
		auto r = parsed("<t>&#0;</t>");
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_invalid_char_ref);
	}

	TEST_CASE("invalid hex character reference") {
		auto r = parsed("<t>&#xD800;</t>");
		REQUIRE_FALSE(r.has_value());
	}

	TEST_CASE("hex character reference") {
		auto r = parsed("<t>&#x41;</t>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::char_data)
					&& tree::get(c).get_string() == "A")
				ok = true;
		CHECK(ok);
	}

	TEST_CASE("attribute value normalizes line breaks to spaces") {
		auto r = parsed("<a b=\"x\ty\"/>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::attr)) {
				for (tref v : tree::get(c).children())
					if (tree::get(v).get_string() == "x y") ok = true;
			}
		CHECK(ok);
	}

	TEST_CASE("text normalizes cr lf to lf") {
		auto r = parsed("<t>a\r\nb</t>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::char_data)
					&& tree::get(c).get_string() == "a\nb")
				ok = true;
		CHECK(ok);
	}

	TEST_CASE("comment inside element with keep_comments") {
		auto r = parsed("<a><!--x--></a>", { .keep_comments = true });
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::comment)) ok = true;
		CHECK(ok);
	}

	TEST_CASE("comment after root with keep_comments") {
		auto r = parsed("<a/><!--x-->", { .keep_comments = true });
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : tree::get(r.value().root).children())
			if (tree::get(c).is(xml_parser::comment)) ok = true;
		CHECK(ok);
	}

	TEST_CASE("processing instruction in document") {
		auto r = parsed("<?target data?><a/>", { .keep_comments = true });
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : tree::get(r.value().root).children())
			if (tree::get(c).is(xml_parser::pi)) ok = true;
		CHECK(ok);
	}

	TEST_CASE("xml declaration requires space before encoding") {
		auto r = parsed("<?xml version=\"1.0\"encoding=\"UTF-8\"?><a/>");
		REQUIRE_FALSE(r.has_value());
	}

	TEST_CASE("large text node") {
		std::string body(100 * 1024, 'x');
		auto r = parsed("<r>" + body + "</r>");
		REQUIRE(r.has_value());
	}

	TEST_CASE("prolog with many spaces") {
		std::string prolog(10000, ' ');
		auto r = parsed(prolog + "<r/>");
		REQUIRE(r.has_value());
	}

	TEST_CASE("max input rejects before parse") {
		auto r = parsed("<a/>", { .max_input = 2 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
	}

	TEST_CASE("xml-max-depth from options repository") {
		// An own repository keeps the value away from the later tests.
		options_repository own;
		options_scope scope(own);
		REQUIRE(ensure_xml_options_declared().has_value());
		REQUIRE(options().set_text("xml-max-depth", "5").has_value());
		auto r1 = parsed("<a><b><c><d><e><f/></e></d></c></b></a>");
		REQUIRE_FALSE(r1.has_value());
		auto r2 = parsed("<a><b><c/></b></a>");
		REQUIRE(r2.has_value());
		CHECK(options().get<size_t>("xml-max-depth") == 5);
	}

	TEST_CASE("deep nesting over max depth prescan") {
		std::string xml;
		for (int i = 0; i < 100000; ++i) xml += "<a>";
		xml += "x";
		for (int i = 0; i < 100000; ++i) xml += "</a>";
		auto r = parsed(xml, { .max_depth = 100 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
		CHECK(r.report().error_attr(label::col) == 100 * 3 + 1);
	}

	TEST_CASE("invalid utf-8 input") {
		const std::string bad = std::string("<a>\xFF</a>", 8);
		auto r = parsed(bad);
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::invalid_utf8);
	}

	TEST_CASE("children of an element keep their order") {
		auto r = parsed("<r>x<a/>y<b/>z<c/></r>");
		REQUIRE(r.has_value());
		std::vector<std::string> parts;
		for_each_content(root_element(r.value()).get(), [&](tref c) {
			parts.push_back(tree::get(c).get_string());
		});
		CHECK(parts == std::vector<std::string>{
			"x", "a", "y", "b", "z", "c" });
	}

	TEST_CASE("20000 children") {
		std::string xml = "<r>";
		for (int i = 0; i < 20000; ++i) xml += "<a/>";
		xml += "</r>";
		auto r = parsed(xml);
		REQUIRE(r.has_value());
		size_t n = 0;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::element)) ++n;
		CHECK(n == 20000);
	}

	TEST_CASE("grammar rejects the pi target xml") {
		for (const std::string xml : {
				"<?xml version=\"1.0\"encoding=\"UTF-8\"?><a/>",
				"<?XmL x?><a/>",
				"<a><?xml version=\"1.0\"?></a>" }) {
			CAPTURE(xml);
			CHECK_FALSE(xml_parser::instance().parse(xml.data(),
				xml.size()).found);
			auto r = parsed(xml);
			REQUIRE_FALSE(r.has_value());
			require_line_col(r.report());
		}
	}

	TEST_CASE("pi targets that start with xml") {
		for (const std::string xml : {
				"<?xml-stylesheet x?><a/>", "<?m x?><a/>" }) {
			CAPTURE(xml);
			auto r = parsed(xml, { .keep_comments = true });
			REQUIRE(r.has_value());
			bool pi = false;
			for (tref c : tree::get(r.value().root).children())
				if (tree::get(c).is(xml_parser::pi)) pi = true;
			CHECK(pi);
		}
	}

	TEST_CASE("depth scan skips comments, cdata, pis and the doctype") {
		auto r = parsed("<!DOCTYPE r [<!-- <a><b> --><?p <c>?>"
			"<!ENTITY e 'x>'>]><r><![CDATA[<a><b>]]><!--<c><d>-->"
			"<?p <e><f>?><g t=\"a>b\"/></r>", { .max_depth = 2 });
		CHECK(r.has_value());
	}

	TEST_CASE("depth scan finds the first tag over the limit") {
		for (const std::string xml : {
				"<a><!--</x>--><b><c/></b></a>",
				"<a t=\"/>\"><b t='/>'><c/></b></a>" }) {
			CAPTURE(xml);
			auto r = parsed(xml, { .max_depth = 2 });
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_message()
				== parser_strings::messages::xml_too_deep);
			CHECK(r.report().error_attr(label::col)
				== static_cast<int64_t>(xml.find("<c") + 1));
		}
	}

	TEST_CASE("xml options in a second repository") {
		REQUIRE(ensure_xml_options_declared().has_value());
		options_repository second;
		options_scope scope(second);
		REQUIRE(ensure_xml_options_declared().has_value());
		REQUIRE(second.find("xml-max-depth"));
		REQUIRE(second.set_text("xml-max-depth", "1").has_value());
		auto r = parsed("<a><b/></a>");
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
	}

	TEST_CASE("long character reference") {
		for (const std::string xml : {
				"<t>&#1000016442979868502655041;</t>",
				"<t>&#x10000000000000041;</t>" }) {
			CAPTURE(xml);
			auto r = parsed(xml);
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_message()
				== parser_strings::messages::xml_invalid_char_ref);
		}
	}

	TEST_CASE("character reference keeps its character") {
		auto a = parsed("<a b=\"x&#10;y\r\nz\"/>");
		REQUIRE(a.has_value());
		std::string value;
		for (tref c : root_element(a.value()).children())
			if (tree::get(c).is(xml_parser::attr))
				for (tref v : tree::get(c).children())
					value = tree::get(v).get_string();
		CHECK(value == "x\ny z");
		auto t = parsed("<t>a&#13;b\r\nc</t>");
		REQUIRE(t.has_value());
		std::string text;
		for (tref c : root_element(t.value()).children())
			if (tree::get(c).is(xml_parser::char_data))
				text = tree::get(c).get_string();
		CHECK(text == "a\rb\nc");
	}

	TEST_CASE("version and standalone values") {
		for (const std::string xml : {
				"<?xml version=\"1.0\" standalone=\"yes\"?><a/>",
				"<?xml version='1.0' standalone='no'?><a/>",
				"<?xml version=\"1.1\"?><a/>" }) {
			CAPTURE(xml);
			CHECK(parsed(xml).has_value());
		}
		for (const std::string xml : {
				"<?xml version=\"2.0\"?><a/>",
				"<?xml version='1.0' standalone='maybe'?><a/>",
				"<?xml version=\"1.0\" standalone='yes\"?><a/>" }) {
			CAPTURE(xml);
			auto r = parsed(xml);
			REQUIRE_FALSE(r.has_value());
			require_line_col(r.report());
		}
	}

	TEST_CASE("each document has one parse tree") {
		for (const std::string xml : {
				"<?p x ?><r/>", "<?p x \t ?><r/>", "<?p ?><r/>",
				"<!DOCTYPE r ><r/>", "<!DOCTYPE r [] ><r/>",
				"<!DOCTYPE r SYSTEM 'a' ><r/>",
				"<!DOCTYPE r SYSTEM 'a' [ <!ENTITY e 'v' > ] ><r/>",
				"<r><![CDATA[]]x]]></r>", "<r><![CDATA[]]]]]></r>",
				"<r><![CDATA[]>]]]></r>", "<r><![CDATA[a]b]]c]]></r>",
				"<?xml version='1.0' encoding='UTF-8' standalone='no' ?><r/>",
				"<!-- a - b --><r a = 'x' b='y' >t &amp; u<b/> </r> <?p?> ",
				"<r>a&#65;&#x42;&lt;b</r>" }) {
			CAPTURE(xml);
			CHECK(parse_trees(xml) == 1);
		}
	}

	TEST_CASE("pi data keeps its trailing white space") {
		auto r = parsed("<?p x  \t?><r/>", { .keep_comments = true });
		REQUIRE(r.has_value());
		std::string data = "none";
		for (tref c : tree::get(r.value().root).children())
			if (tree::get(c).is(xml_parser::pi)) data = child_text(c);
		CHECK(data == "x  \t");
	}

	TEST_CASE("pi with 8000 trailing spaces") {
		auto r = parsed("<?p x" + std::string(8000, ' ') + "?><r/>",
			{ .keep_comments = true });
		REQUIRE(r.has_value());
		for (tref c : tree::get(r.value().root).children())
			if (tree::get(c).is(xml_parser::pi))
				CHECK(child_text(c).size() == 8001);
	}

	TEST_CASE("repository limits never remove a caller limit") {
		options_repository own;
		options_scope scope(own);
		REQUIRE(ensure_xml_options_declared().has_value());
		const std::string deep = "<a><b/></a>";
		auto depth_rejected = [&] {
			return !parsed(deep, { .max_depth = 1 }).has_value();
		};
		auto input_rejected = [&] {
			return !parsed(deep, { .max_input = 4 }).has_value();
		};
		for (const char* name : { "xml-max-depth", "xml-max-input" }) {
			CAPTURE(name);
			REQUIRE(own.set_text(name, "5").has_value());
			REQUIRE(own.reset_option(name).has_value());
			CHECK(depth_rejected());
			CHECK(input_rejected());
			REQUIRE(own.set_text(name, "0").has_value());
			CHECK(depth_rejected());
			CHECK(input_rejected());
			REQUIRE(own.set_text(name, "100").has_value());
			CHECK(depth_rejected());
			CHECK(input_rejected());
			REQUIRE(own.reset_option(name).has_value());
		}
		REQUIRE(own.set_text("xml-max-input", "4").has_value());
		CHECK_FALSE(parsed(deep, { .max_input = 100 }).has_value());
		CHECK_FALSE(parsed(deep).has_value());
		REQUIRE(own.set_text("xml-max-input", "100").has_value());
		CHECK(parsed(deep, { .max_input = 0 }).has_value());
	}

	TEST_CASE("doctype keeps its name and its entity declarations") {
		auto r = parsed("<!DOCTYPE r [<!ENTITY e \"value\"><!-- c -->"
			"<?p x?><!ENTITY f 'it\"s'><!ENTITY g \"\">]><r/>");
		REQUIRE(r.has_value());
		const tree* doctype = nullptr;
		for (tref c : tree::get(r.value().root).children())
			if (tree::get(c).is(xml_parser::doctype)) doctype = &tree::get(c);
		REQUIRE(doctype != nullptr);
		CHECK(doctype->get_string() == "r");
		std::vector<std::string> decls;
		for (tref c : doctype->children()) {
			REQUIRE(tree::get(c).is(xml_parser::entity_decl));
			decls.push_back(tree::get(c).get_string() + "=" + child_text(c));
		}
		CHECK(decls == std::vector<std::string>{
			"e=value", "f=it\"s", "g=" });
		auto plain = parsed("<!DOCTYPE d><d/>");
		REQUIRE(plain.has_value());
		for (tref c : tree::get(plain.value().root).children())
			if (tree::get(c).is(xml_parser::doctype)) {
				CHECK(tree::get(c).get_string() == "d");
				CHECK(tree::get(c).children_size() == 0);
			}
	}

	TEST_CASE("cdata bodies with brackets") {
		const std::vector<std::pair<std::string, std::string>> cases = {
			{ "<r><![CDATA[]>]]></r>", "]>" },
			{ "<r><![CDATA[]]x]]></r>", "]]x" },
			{ "<r><![CDATA[a]]]></r>", "a]" },
			{ "<r><![CDATA[]]]]></r>", "]]" },
			{ "<r><![CDATA[]]]]]]></r>", "]]]]" },
			{ "<r><![CDATA[]]]x]>]]></r>", "]]]x]>" },
			{ "<r><![CDATA[]]></r>", "" },
			{ "<r><![CDATA[" + std::string(1000, ']') + "]]></r>",
				std::string(1000, ']') } };
		for (const auto& [xml, body] : cases) {
			CAPTURE(xml);
			auto r = parsed(xml);
			REQUIRE(r.has_value());
			std::string got = "none";
			for (tref c : root_element(r.value()).children())
				if (tree::get(c).is(xml_parser::cdsect))
					got = tree::get(c).get_string();
			CHECK(got == body);
		}
		CHECK_FALSE(parsed("<r><![CDATA[a]]>b]]></r>").has_value());
	}

	TEST_CASE("malformed declarations") {
		for (const std::string xml : {
				" <?xml version=\"1.0\"?><r/>",
				"<?XML version=\"1.0\"?><r/>",
				"<!DOCTYPE r><!DOCTYPE r><r/>",
				"<r/><!DOCTYPE r>",
				"<?xml version=\"1.0\" encoding=\"UTF&#45;8\"?><r/>",
				"<?xml version=\"1.0\" encoding=\"8UTF\"?><r/>" }) {
			CAPTURE(xml);
			auto r = parsed(xml);
			REQUIRE_FALSE(r.has_value());
			require_line_col(r.report());
		}
	}

	TEST_CASE("name start characters at the range bounds") {
		for (const std::string xml : {
				"<\U00010000/>", "<\U0001FFFE/>", "<\U000E0001/>",
				"<\U000EFFFF/>", "<a\U000EFFFF/>" }) {
			CAPTURE(xml);
			auto r = parsed(xml);
			REQUIRE(r.has_value());
			CHECK(root_element(r.value()).get_string() == xml.substr(1,
				xml.size() - 3));
		}
		for (const std::string xml : { "<\U000F0000/>", "<a\U0010FFFD/>" }) {
			CAPTURE(xml);
			CHECK_FALSE(parsed(xml).has_value());
		}
	}

	TEST_CASE("dtd literals") {
		for (const std::string xml : {
				"<!DOCTYPE r SYSTEM \"x?a=1&b=2\"><r/>",
				"<!DOCTYPE r SYSTEM \"it's.dtd\"><r/>",
				"<!DOCTYPE r SYSTEM 'a\"b'><r/>",
				"<!DOCTYPE r PUBLIC \"it's\" \"r.dtd\"><r/>",
				"<!DOCTYPE r PUBLIC '-//A B//EN (x+y,z./:=?;!*#@$_%)' 'r'><r/>",
				"<!DOCTYPE r [<!ENTITY e \"<\">]><r/>" }) {
			CAPTURE(xml);
			CHECK(parsed(xml).has_value());
		}
		for (const std::string xml : {
				"<!DOCTYPE r PUBLIC \"\u00E9\" \"r.dtd\"><r/>",
				"<!DOCTYPE r PUBLIC \"a<b\" \"r.dtd\"><r/>",
				"<!DOCTYPE r PUBLIC \"a\tb\" \"r.dtd\"><r/>",
				"<!DOCTYPE r PUBLIC 'it's' 'r.dtd'><r/>",
				"<!DOCTYPE r [<!ENTITY e \"%p;\">]><r/>" }) {
			CAPTURE(xml);
			CHECK_FALSE(parsed(xml).has_value());
		}
	}

	TEST_CASE("line ends become lf in every node kind") {
		for (const std::string nl : { "\r\n", "\r" }) {
			CAPTURE(nl.size());
			const std::string v = "a" + nl + "b" + nl;
			auto r = parsed("<!DOCTYPE r [<!ENTITY e \"" + v + "\">]>"
				"<r x=\"" + v + "\"><![CDATA[" + v + "]]><!--" + v + "-->"
				"<?p " + v + "?>" + v + "</r>", { .keep_comments = true });
			REQUIRE(r.has_value());
			std::vector<std::string> got;
			for (tref c : tree::get(r.value().root).children())
				if (tree::get(c).is(xml_parser::doctype))
					for (tref d : tree::get(c).children())
						got.push_back(child_text(d));
			for (tref c : root_element(r.value()).children()) {
				const tree& ch = tree::get(c);
				if (ch.is(xml_parser::nonterminal::name)) continue;
				if (ch.is(xml_parser::attr) || ch.is(xml_parser::pi))
					got.push_back(child_text(c));
				else got.push_back(ch.get_string());
			}
			CHECK(got == std::vector<std::string>{
				"a\nb\n", "a b ", "a\nb\n", "a\nb\n", "a\nb\n", "a\nb\n" });
		}
	}

	TEST_CASE("error positions") {
		struct pos_case {
			std::string xml;
			int64_t loc, line, col;
			read_options o = {};
		};
		const std::vector<pos_case> cases = {
			{ "<r>\u00E9\n</x>", 5, 2, 1 },
			{ "<r>\r</x>", 4, 2, 1 },
			{ "<r>\r\n</x>", 5, 2, 1 },
			{ "<r>\r\r\n<1/></r>", 7, 3, 2 },
			{ "<a x=\"&#0;\"/>", 6, 1, 7 },
			{ "<a x=\"\u00E9&#0;\"/>", 7, 1, 8 },
			{ "<a\r\nx='\r\n&#0;'/>", 9, 3, 1 },
			{ "<t>\r\n\u00E9&#0;</t>", 6, 2, 2 },
			{ "<t>ab]]></t>", 5, 1, 6 },
			{ "<a/>", 2, 1, 3, { .max_input = 2 } },
			{ "<a>\r<b>\r\n<c/></b></a>", 9, 3, 1, { .max_depth = 2 } },
		};
		for (const auto& c : cases) {
			CAPTURE(c.xml);
			auto r = parsed(c.xml, c.o);
			REQUIRE_FALSE(r.has_value());
			CHECK(error_attr(r.report(), label::loc) == c.loc);
			CHECK(error_attr(r.report(), label::line) == c.line);
			CHECK(error_attr(r.report(), label::col) == c.col);
		}
		auto bad = parsed(std::string("<a>\r\n\xFF</a>", 10));
		REQUIRE_FALSE(bad.has_value());
		CHECK(bad.report().first_error_code() == diagnostics::code::invalid_utf8);
		CHECK(error_attr(bad.report(), label::byte) == 5);
		CHECK(error_attr(bad.report(), label::line) == 2);
		CHECK(error_attr(bad.report(), label::col) == 1);
	}

	TEST_CASE("duplicate attribute and encoding errors name the exact place") {
		const std::vector<std::tuple<std::string, std::string_view, int64_t,
				int64_t>> cases = {
			{ "<r a=\"1\"\n  a=\"2\"/>",
				parser_strings::messages::xml_duplicate_attribute, 2, 3 },
			{ "<?xml version=\"1.0\"\n encoding=\"latin1\"?><r/>",
				parser_strings::messages::xml_encoding_not_utf8, 2, 12 } };
		for (const auto& [xml, msg, line, col] : cases) {
			CAPTURE(xml);
			auto r = parsed(xml);
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_message() == msg);
			CHECK(error_attr(r.report(), label::line) == line);
			CHECK(error_attr(r.report(), label::col) == col);
		}
	}

	TEST_CASE("xml declaration keeps its version") {
		for (const std::string v : { "1.0", "1.1", "1.10" }) {
			CAPTURE(v);
			auto r = parsed("<?xml version='" + v + "'?><r/>");
			REQUIRE(r.has_value());
			std::string got = "none";
			for (tref c : tree::get(r.value().root).children())
				if (tree::get(c).is(xml_parser::xml_decl))
					got = tree::get(c).get_string();
			CHECK(got == v);
		}
	}
}

TEST_SUITE("xml reader: slice 2") {
	TEST_CASE("entities expand in text and in attribute values") {
		struct expand_case {
			std::string decls, body, text, attr;
		};
		const std::vector<expand_case> cases = {
			{ "<!ENTITY e \"v\">", "<r x=\"a&e;b\">a&e;b</r>", "avb", "avb" },
			{ "<!ENTITY a \"&b;!\"><!ENTITY b \"&c;?\"><!ENTITY c \"x\">",
				"<r x=\"&a;\">&a;</r>", "x?!", "x?!" },
			{ "<!ENTITY a \"&b;\"><!ENTITY b \"x\">", "<r x=\"&a;\">&a;</r>",
				"x", "x" },
			{ "<!ENTITY q '\"'>", "<r x=\"&q;\">&q;</r>", "\"", "\"" },
			{ "<!ENTITY t \"a&#10;b\">", "<r x=\"&t;\">&t;</r>", "a\nb", "a b" },
			{ "<!ENTITY t \"a&#38;#10;b\">", "<r x=\"&t;\">&t;</r>",
				"a\nb", "a\nb" },
			{ "<!ENTITY e \"a&lt;b\">", "<r x=\"&e;\">&e;</r>", "a<b", "a<b" },
			{ "<!ENTITY e \"&#38;#38;\">", "<r x=\"&e;\">&e;</r>", "&", "&" },
			{ "<!ENTITY e \"]]&#62;\">", "<r x=\"&e;\"/>", "", "]]>" },
			{ "<!ENTITY lt \"&#38;#60;\"><!ENTITY amp \"x\">",
				"<r x=\"&amp;&lt;\">&lt;&amp;</r>", "<&", "&<" },
			{ "<!ENTITY a \"&x;\">", "<r x=\"v\">v</r>", "v", "v" },
		};
		for (const auto& c : cases) {
			const std::string xml = doc(c.decls, c.body);
			CAPTURE(xml);
			auto r = parsed(xml);
			REQUIRE(r.has_value());
			CHECK(text_of(r.value()) == c.text);
			CHECK(attr_of(r.value(), "x") == c.attr);
		}
	}

	TEST_CASE("entity errors") {
		struct error_case {
			std::string xml;
			std::string_view msg;
			diagnostics::code code;
			int64_t line, col;
			std::string name;
		};
		using diagnostics::code;
		using m = parser_strings::messages;
		const std::vector<error_case> cases = {
			{ doc("<!ENTITY e 'v'>", "<r>&x;</r>"), m::xml_undeclared_entity,
				code::not_found, 2, 4, "x" },
			{ "<r>\n<a b='&x;'/></r>", m::xml_undeclared_entity,
				code::not_found, 2, 7, "x" },
			{ doc("<!ENTITY a \"&x;\">", "<r>&a;</r>"),
				m::xml_undeclared_entity, code::not_found, 2, 4, "x" },
			{ doc("<!ENTITY a \"&a;\">", "<r>&a;</r>"), m::xml_entity_cycle,
				code::parse_error, 2, 4, "a" },
			{ doc("<!ENTITY a \"&b;\"><!ENTITY b \"&a;\">", "<r>x&a;</r>"),
				m::xml_entity_cycle, code::parse_error, 2, 5, "a" },
			{ doc("<!ENTITY a \"&b;\"><!ENTITY b \"&c;\"><!ENTITY c \"&a;\">",
				"<r>&a;</r>"), m::xml_entity_cycle, code::parse_error, 2, 4, "a" },
			{ doc("<!ENTITY a \"&b;\"><!ENTITY b \"&a;\">", "<r x=\"&a;\"/>"),
				m::xml_entity_cycle, code::parse_error, 2, 7, "a" },
			{ doc("<!ENTITY e \"a<b\">", "<r x=\"&e;\"/>"),
				m::xml_lt_in_attribute_entity, code::parse_error, 2, 7, "e" },
			{ doc("<!ENTITY e \"a&#60;b\">", "<r x=\"&e;\"/>"),
				m::xml_lt_in_attribute_entity, code::parse_error, 2, 7, "e" },
			{ doc("<!ENTITY a \"&e;\"><!ENTITY e \"a<b\">", "<r x=\"&a;\"/>"),
				m::xml_lt_in_attribute_entity, code::parse_error, 2, 7, "e" },
			{ doc("<!ENTITY e \"]]&#62;\">", "<r>&e;</r>"),
				m::xml_cdata_end_in_text, code::parse_error, 2, 4, "e" },
			{ doc("<!ENTITY e \"&#38;\">", "<r>&e;</r>"),
				m::xml_entity_bad_reference, code::parse_error, 2, 4, "e" },
			{ doc("<!ENTITY e \"&#38;1;\">", "<r x='&e;'/>"),
				m::xml_entity_bad_reference, code::parse_error, 2, 7, "e" },
			{ doc("<!ENTITY e \"&#38;#0;\">", "<r>&e;</r>"),
				m::xml_invalid_char_ref, code::parse_error, 2, 4, "e" },
			{ doc("<!ENTITY e \"a&#0;\">", "<r/>"), m::xml_invalid_char_ref,
				code::parse_error, 1, 27, "e" },
		};
		for (const auto& c : cases) {
			CAPTURE(c.xml);
			auto r = parsed(c.xml);
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_message() == c.msg);
			CHECK(r.report().first_error_code() == c.code);
			CHECK(error_attr(r.report(), label::line) == c.line);
			CHECK(error_attr(r.report(), label::col) == c.col);
			CHECK(r.report().error_text_attr(label::name) == c.name);
		}
	}

	TEST_CASE("the depth label counts the entities on the stack") {
		auto r = parsed(doc(
			"<!ENTITY a \"&b;\"><!ENTITY b \"&c;\"><!ENTITY c \"&a;\">",
			"<r>&a;</r>"));
		REQUIRE_FALSE(r.has_value());
		CHECK(error_attr(r.report(), label::depth) == 3);
	}

	TEST_CASE("an undeclared entity with an external subset") {
		auto r = parsed("<!DOCTYPE r SYSTEM \"r.dtd\" [<!ENTITY e \"v\">]>\n"
			"<r x=\"&x;\">&e;&x;</r>");
		REQUIRE(r.has_value());
		CHECK(text_of(r.value()) == "v&x;");
		CHECK(attr_of(r.value(), "x") == "&x;");
		const auto w = warning_index(r.report(),
			parser_strings::messages::xml_undeclared_entity);
		REQUIRE(w);
		// The attribute expands before the content, so its warning comes first.
		CHECK(r.report().num_attr(*w, label::line) == 2);
		CHECK(r.report().num_attr(*w, label::col) == 7);
		auto s = parsed("<?xml version=\"1.0\" standalone=\"yes\"?>"
			"<!DOCTYPE r SYSTEM \"r.dtd\">\n<r>&x;</r>");
		REQUIRE_FALSE(s.has_value());
		CHECK(s.report().first_error_code() == diagnostics::code::not_found);
		auto n = parsed("<?xml version=\"1.0\" standalone=\"no\"?>"
			"<!DOCTYPE r SYSTEM \"r.dtd\">\n<r>&x;</r>");
		CHECK(n.has_value());
	}

	TEST_CASE("billion laughs with a limit of 1 MiB") {
		for (const std::string body : { "<r>&a9;</r>", "<r x='&a9;'/>" }) {
			CAPTURE(body);
			auto r = parsed(doc(laughs("lol"), body),
				{ .max_entity_expansion = 1 << 20 });
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
			CHECK(r.report().first_error_message()
				== parser_strings::messages::xml_entity_expansion_too_long);
			CHECK(error_attr(r.report(), label::limit) == 1 << 20);
			CHECK(error_attr(r.report(), label::line) == 2);
		}
	}

	TEST_CASE("empty entities count the text that names them") {
		auto r = parsed(doc(laughs(""), "<r>&a9;</r>"),
			{ .max_entity_expansion = 1 << 20 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
	}

	TEST_CASE("the limit allows an expansion below it") {
		auto r = parsed(doc(laughs("lol", 4), "<r>&a3;</r>"),
			{ .max_entity_expansion = 1 << 20 });
		REQUIRE(r.has_value());
		CHECK(text_of(r.value()).size() == 3000);
		auto u = parsed(doc(laughs("lol", 4), "<r>&a3;</r>"),
			{ .max_entity_expansion = 0 });
		REQUIRE(u.has_value());
		CHECK(text_of(u.value()).size() == 3000);
	}

	TEST_CASE("the limit counts over the whole document") {
		const std::string e(100, 'v');
		const std::string xml = doc("<!ENTITY e \"" + e + "\">",
			"<r x=\"&e;\">&e;<a/>&e;</r>");
		CHECK(parsed(xml, { .max_entity_expansion = 300 }).has_value());
		auto r = parsed(xml, { .max_entity_expansion = 250 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
		// The attribute of r expands before the content, so the second text
		// reference goes over.
		CHECK(error_attr(r.report(), label::col) == 19);
		options_repository own;
		options_scope scope(own);
		REQUIRE(ensure_xml_options_declared().has_value());
		REQUIRE(own.set_text("xml-max-entity-expansion", "250").has_value());
		CHECK_FALSE(parsed(xml).has_value());
		CHECK_FALSE(parsed(xml, { .max_entity_expansion = 1000 }).has_value());
	}

	TEST_CASE("chain of 10000 entities") {
		std::string d;
		const size_t n = 10000;
		for (size_t i = 0; i < n; ++i)
			d += "<!ENTITY e" + std::to_string(i) + " \"&e"
				+ std::to_string(i + 1) + ";\">";
		d += "<!ENTITY e" + std::to_string(n) + " \"x\">";
		auto r = parsed(doc(d, "<r>&e0;</r>"));
		REQUIRE(r.has_value());
		CHECK(text_of(r.value()) == "x");
	}

	TEST_CASE("text with 50000 references") {
		std::string body = "<r>";
		for (int i = 0; i < 50000; ++i) body += "&e;";
		body += "</r>";
		auto r = parsed(doc("<!ENTITY e \"ab\">", body));
		REQUIRE(r.has_value());
		CHECK(text_of(r.value()).size() == 100000);
	}

	TEST_CASE("rdf fixture expands the entities in its attributes") {
		const std::string path = TAU_XML_RDF_MINI_FILE;
		REQUIRE_FALSE(path.empty());
		std::ifstream in(path, std::ios::binary);
		REQUIRE(in.good());
		std::ostringstream ss;
		ss << in.rdbuf();
		auto r = parsed(ss.str());
		REQUIRE(r.has_value());
		CHECK(attr_of(r.value(), "xmlns:rdf")
			== "http://www.w3.org/1999/02/22-rdf-syntax-ns#");
		CHECK(attr_of(r.value(), "xmlns:owl") == "http://www.w3.org/2002/07/owl#");
	}

	TEST_CASE("the default limit stops billion laughs") {
		CHECK(read_options{}.max_entity_expansion == 16777216);
		auto r = parsed(doc(laughs("lol"), "<r>&a9;</r>"));
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
		CHECK(error_attr(r.report(), label::limit) == 16777216);
		// 3 * 10^7 bytes: over the default limit, and complete with no limit.
		const std::string big = doc(laughs("lol", 8), "<r>&a7;</r>");
		CHECK_FALSE(parsed(big).has_value());
		auto u = parsed(big, { .max_entity_expansion = 0 });
		REQUIRE(u.has_value());
		CHECK(text_of(u.value()).size() == 30000000);
	}
}

namespace {

constexpr std::string_view xml_ns = "http://www.w3.org/XML/1998/namespace";
constexpr std::string_view xmlns_ns = "http://www.w3.org/2000/xmlns/";

tref root_of(const document& d) { return root_element(d).get(); }

// The element children of @p el, in source order.
std::vector<tref> elements_of(tref el) {
	std::vector<tref> v;
	for_each_content(el, [&](tref c) {
		if (is(c, xml_parser::element)) v.push_back(c);
	});
	return v;
}

tref attribute_of(tref el, std::string_view qname) {
	tref found = nullptr;
	for_each_attribute(el, [&](tref a) {
		if (tree::get(a).get_string() == qname) found = a;
	});
	return found;
}

// @p n nested elements, each with its own prefix, and xml:base="a/" on each.
std::string deep_document(int n, bool bases) {
	std::string xml;
	for (int i = 0; i < n; ++i)
		xml += "<p" + std::to_string(i) + ":e xmlns:p" + std::to_string(i)
			+ "=\"u" + std::to_string(i) + "\"" + (bases ? " xml:base=\"a/\"" : "")
			+ ">";
	for (int i = n - 1; i >= 0; --i) xml += "</p" + std::to_string(i) + ":e>";
	return xml;
}

std::string base_of(tref el) {
	const auto b = base_iri(el);
	return b ? std::string(*b) : std::string("none");
}

} // namespace

TEST_SUITE("xml reader: slice 3") {
	TEST_CASE("element names and their namespaces") {
		auto d = parsed("<r xmlns=\"u\"><a/></r>");
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		CHECK(namespace_iri(r) == "u");
		CHECK(prefix(r) == "");
		CHECK(local_name(r) == "r");
		CHECK(namespace_iri(elements_of(r)[0]) == "u");
		auto p = parsed("<p:r xmlns:p=\"u\"><p:a/></p:r>");
		REQUIRE(p.has_value());
		const tref pr = root_of(p.value());
		CHECK(namespace_iri(pr) == "u");
		CHECK(prefix(pr) == "p");
		CHECK(local_name(pr) == "r");
		CHECK(namespace_iri(elements_of(pr)[0]) == "u");
		CHECK(local_name(elements_of(pr)[0]) == "a");
	}

	TEST_CASE("the scope of a declaration") {
		auto o = parsed("<r xmlns:p=\"u\"><a xmlns:p=\"v\"><p:b/></a><p:c/></r>");
		REQUIRE(o.has_value());
		const auto kids = elements_of(root_of(o.value()));
		CHECK(namespace_iri(elements_of(kids[0])[0]) == "v");
		CHECK(namespace_iri(kids[1]) == "u");
		auto e = parsed("<r xmlns=\"u\"><a xmlns=\"\"><b/></a></r>");
		REQUIRE(e.has_value());
		const tref a = elements_of(root_of(e.value()))[0];
		CHECK(namespace_iri(a) == "");
		CHECK(namespace_iri(elements_of(a)[0]) == "");
		auto rel = parsed("<r xmlns=\"rel/ns\"/>");
		REQUIRE(rel.has_value());
		CHECK(namespace_iri(root_of(rel.value())) == "rel/ns");
	}

	TEST_CASE("attribute names and their namespaces") {
		auto d = parsed("<r xmlns=\"u\" xmlns:p=\"v\" x=\"1\" p:y=\"2\""
			" xml:lang=\"en\"/>");
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		CHECK(namespace_iri(attribute_of(r, "x")) == "");
		CHECK(namespace_iri(attribute_of(r, "p:y")) == "v");
		CHECK(local_name(attribute_of(r, "p:y")) == "y");
		CHECK(namespace_iri(attribute_of(r, "xml:lang")) == xml_ns);
		CHECK(namespace_iri(attribute_of(r, "xmlns")) == xmlns_ns);
		CHECK(namespace_iri(attribute_of(r, "xmlns:p")) == xmlns_ns);
		CHECK(child_text(attribute_of(r, "p:y")) == "2");
		CHECK(parsed("<r xmlns:xml=\"http://www.w3.org/XML/1998/namespace\"/>")
			.has_value());
		CHECK(parsed("<r xmlns=\"u\" x=\"1\" p:x=\"2\" xmlns:p=\"u\"/>")
			.has_value());
	}

	TEST_CASE("namespace errors") {
		struct ns_case {
			std::string xml;
			std::string_view msg;
			diagnostics::code code;
			std::string at;
			std::string name;
		};
		using diagnostics::code;
		using m = parser_strings::messages;
		const std::vector<ns_case> cases = {
			{ "<r>\n<a xmlns:p=\"u\"/><p:b/></r>", m::xml_unbound_prefix,
				code::not_found, "p:b", "p" },
			{ "<r q:x=\"1\"/>", m::xml_unbound_prefix, code::not_found,
				"q:x", "q" },
			{ "<r xmlns:xml=\"u\"/>", m::xml_reserved_namespace,
				code::parse_error, "xmlns:xml", "xml" },
			{ "<r xmlns:xmlns=\"http://www.w3.org/2000/xmlns/\"/>",
				m::xml_reserved_namespace, code::parse_error, "xmlns:xmlns",
				"xmlns" },
			{ "<r xmlns:p=\"http://www.w3.org/XML/1998/namespace\"/>",
				m::xml_reserved_namespace, code::parse_error, "xmlns:p", "p" },
			{ "<r xmlns:p=\"http://www.w3.org/2000/xmlns/\"/>",
				m::xml_reserved_namespace, code::parse_error, "xmlns:p", "p" },
			{ "<r xmlns=\"http://www.w3.org/2000/xmlns/\"/>",
				m::xml_reserved_namespace, code::parse_error, "xmlns", "" },
			{ "<r xmlns=\"http://www.w3.org/XML/1998/namespace\"/>",
				m::xml_reserved_namespace, code::parse_error, "xmlns", "" },
			{ "<xmlns:a/>", m::xml_reserved_namespace, code::parse_error,
				"xmlns:a", "xmlns" },
			{ "<r xmlns:p=\"\"/>", m::xml_empty_prefix_binding,
				code::parse_error, "xmlns:p", "p" },
			{ "<a:b:c/>", m::xml_name_not_qname, code::parse_error, "a:b:c",
				"a:b:c" },
			{ "<:a/>", m::xml_name_not_qname, code::parse_error, ":a", ":a" },
			{ "<a:/>", m::xml_name_not_qname, code::parse_error, "a:", "a:" },
			{ "<a:1/>", m::xml_name_not_qname, code::parse_error, "a:1", "a:1" },
			{ "<r a:b:c=\"1\"/>", m::xml_name_not_qname, code::parse_error,
				"a:b:c", "a:b:c" },
			{ "<r xmlns:p=\"u\" xmlns:q=\"u\" p:x=\"1\" q:x=\"2\"/>",
				m::xml_duplicate_expanded_attribute, code::parse_error, "q:x",
				"q:x" },
		};
		for (const auto& c : cases) {
			CAPTURE(c.xml);
			auto r = parsed(c.xml);
			REQUIRE_FALSE(r.has_value());
			CHECK(r.report().first_error_message() == c.msg);
			CHECK(r.report().first_error_code() == c.code);
			const size_t at = c.xml.find(c.at);
			const size_t line_start = c.xml.rfind('\n', at);
			const int64_t line = 1 + std::count(c.xml.begin(),
				c.xml.begin() + static_cast<std::ptrdiff_t>(at), '\n');
			const int64_t col = static_cast<int64_t>(line_start
				== std::string::npos ? at + 1 : at - line_start);
			CHECK(error_attr(r.report(), label::line) == line);
			CHECK(error_attr(r.report(), label::col) == col);
			CHECK(r.report().error_text_attr(label::name) == c.name);
		}
	}

	TEST_CASE("no colon in an entity name or a pi target") {
		const std::string e = "<!DOCTYPE r [<!ENTITY a:b \"x\">]><r/>";
		auto r = parsed(e);
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_name_not_qname);
		CHECK(error_attr(r.report(), label::col)
			== static_cast<int64_t>(e.find("a:b") + 1));
		auto p = parsed("<?a:b x?><r/>");
		REQUIRE_FALSE(p.has_value());
		CHECK(p.report().first_error_message()
			== parser_strings::messages::xml_name_not_qname);
		CHECK(error_attr(p.report(), label::col) == 3);
	}

	TEST_CASE("the rdf fixture resolves its names") {
		const std::string path = TAU_XML_RDF_MINI_FILE;
		REQUIRE_FALSE(path.empty());
		std::ifstream in(path, std::ios::binary);
		REQUIRE(in.good());
		std::ostringstream ss;
		ss << in.rdbuf();
		auto r = parsed(ss.str(), { .base_iri = "http://example.org/onto" });
		REQUIRE(r.has_value());
		const tref root = root_of(r.value());
		CHECK(namespace_iri(root) == "http://www.w3.org/1999/02/22-rdf-syntax-ns#");
		CHECK(local_name(root) == "RDF");
		const tref onto = elements_of(root)[0];
		CHECK(namespace_iri(onto) == "http://www.w3.org/2002/07/owl#");
		CHECK(local_name(onto) == "Ontology");
		CHECK(base_of(onto) == "http://example.org/onto");
		const tref about = attribute_of(onto, "rdf:about");
		CHECK(namespace_iri(about) == "http://www.w3.org/1999/02/22-rdf-syntax-ns#");
		CHECK(child_text(about) == "");
	}

	TEST_CASE("xml:base") {
		struct base_case {
			std::string document_base, xml, root, child;
		};
		const std::vector<base_case> cases = {
			{ "http://e/d/f", "<r><a/></r>", "http://e/d/f", "http://e/d/f" },
			{ "http://e/d/f", "<r xml:base=\"x/\"><a xml:base=\"y\"/></r>",
				"http://e/d/x/", "http://e/d/x/y" },
			{ "", "<r xml:base=\"http://e/\"><a/></r>", "http://e/",
				"http://e/" },
			{ "http://e/d#f", "<r xml:base=\"\"><a/></r>", "http://e/d",
				"http://e/d" },
			{ "http://e/a/b/c", "<r xml:base=\"../x\"><a/></r>", "http://e/a/x",
				"http://e/a/x" },
			{ "http://e/", "<r xml:base=\"a b/\"><a xml:base=\"c\"/></r>",
				"http://e/a%20b/", "http://e/a%20b/c" },
			{ "", "<r><a/></r>", "none", "none" },
		};
		for (const auto& c : cases) {
			CAPTURE(c.xml);
			auto r = parsed(c.xml, { .base_iri = c.document_base });
			REQUIRE(r.has_value());
			const tref root = root_of(r.value());
			CHECK(base_of(root) == c.root);
			CHECK(base_of(elements_of(root)[0]) == c.child);
		}
	}

	TEST_CASE("an absolute xml:base loses its dot segments") {
		auto r = parsed("<r xml:base=\"http://e/a/./../b/\">"
			"<a xml:base=\"c/../d\"/></r>");
		REQUIRE(r.has_value());
		const tref root = root_of(r.value());
		CHECK(base_of(root) == "http://e/b/");
		CHECK(base_of(elements_of(root)[0]) == "http://e/b/d");
	}

	TEST_CASE("xml:lang is inherited") {
		auto r = parsed("<r xml:lang=\"en\"><a/><b xml:lang=\"fr\"><c/></b>"
			"<d xml:lang=\"\"><e/></d></r>", { .base_iri = "http://e/" });
		REQUIRE(r.has_value());
		auto lang_of = [](tref el) {
			const auto l = language(el);
			return l ? std::string(*l) : std::string("none");
		};
		const tref root = root_of(r.value());
		const auto kids = elements_of(root);
		CHECK(lang_of(root) == "en");
		CHECK(lang_of(kids[0]) == "en");
		CHECK(lang_of(kids[1]) == "fr");
		CHECK(lang_of(elements_of(kids[1])[0]) == "fr");
		CHECK(lang_of(kids[2]) == "none");
		CHECK(lang_of(elements_of(kids[2])[0]) == "none");
		CHECK(base_of(kids[1]) == "http://e/");
		auto n = parsed("<r><a/></r>");
		REQUIRE(n.has_value());
		CHECK(lang_of(root_of(n.value())) == "none");
	}

	TEST_CASE("a relative xml:base with no absolute base") {
		const std::string xml = "<r>\n<a xml:base=\"x/\"><b/></a></r>";
		auto r = parsed(xml);
		REQUIRE(r.has_value());
		const tref a = elements_of(root_of(r.value()))[0];
		CHECK(base_of(a) == "x/");
		CHECK(base_of(elements_of(a)[0]) == "x/");
		const auto w = warning_index(r.report(),
			parser_strings::messages::xml_relative_base);
		REQUIRE(w);
		CHECK(r.report().num_attr(*w, label::line) == 2);
		CHECK(r.report().num_attr(*w, label::col) == 14);
	}

	TEST_CASE("three nested xml:base scopes with a relative middle base") {
		auto r = parsed("<r xml:base=\"http://e/a/\"><m xml:base=\"b/\">"
			"<l xml:base=\"../c\"><x/></l></m></r>");
		REQUIRE(r.has_value());
		const tref root = root_of(r.value());
		const tref m = elements_of(root)[0];
		const tref l = elements_of(m)[0];
		CHECK(base_of(root) == "http://e/a/");
		CHECK(base_of(m) == "http://e/a/b/");
		CHECK(base_of(l) == "http://e/a/c");
		CHECK(base_of(elements_of(l)[0]) == "http://e/a/c");
	}

	TEST_CASE("an absolute xml:base under a relative base starts a new chain") {
		auto r = parsed("<r xml:base=\"x/\"><a xml:base=\"y/\"/>"
			"<b xml:base=\"http://e/\"><c xml:base=\"z\"/></b></r>");
		REQUIRE(r.has_value());
		const tref root = root_of(r.value());
		const auto kids = elements_of(root);
		CHECK(base_of(root) == "x/");
		CHECK(base_of(kids[0]) == "y/");
		CHECK(base_of(kids[1]) == "http://e/");
		CHECK(base_of(elements_of(kids[1])[0]) == "http://e/z");
		CHECK(warning_index(r.report(),
			parser_strings::messages::xml_relative_base));
	}

	TEST_CASE("the document base loses its dot segments as an xml:base does") {
		auto r = parsed("<r><a xml:base=\"\"/></r>",
			{ .base_iri = "http://e/a/./../d#f" });
		REQUIRE(r.has_value());
		const tref root = root_of(r.value());
		CHECK(base_of(root) == "http://e/d#f");
		CHECK(base_of(elements_of(root)[0]) == "http://e/d");
	}

	TEST_CASE("an invalid base") {
		const std::string xml = "<r xml:base=\"http://e/%zz\"/>";
		auto r = parsed(xml);
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_invalid_base);
		CHECK(error_attr(r.report(), label::col) == 14);
		auto rel = parsed("<r xml:base=\"%zz\"/>", { .base_iri = "http://e/" });
		REQUIRE_FALSE(rel.has_value());
		CHECK(rel.report().first_error_message()
			== parser_strings::messages::xml_invalid_base);
		auto doc_base = parsed("<r/>", { .base_iri = "not an iri" });
		REQUIRE_FALSE(doc_base.has_value());
		CHECK(doc_base.report().first_error_message()
			== parser_strings::messages::xml_invalid_base);
	}

	TEST_CASE("the limit on the bytes of the bases") {
		std::string xml;
		for (int i = 0; i < 100; ++i) xml += "<a xml:base=\"a/\">";
		for (int i = 0; i < 100; ++i) xml += "</a>";
		auto ok = parsed(xml, { .base_iri = "http://e/" });
		REQUIRE(ok.has_value());
		tref el = root_of(ok.value());
		for (int i = 1; i < 100; ++i) el = elements_of(el)[0];
		std::string expect = "http://e/";
		for (int i = 0; i < 100; ++i) expect += "a/";
		CHECK(base_of(el) == expect);
		auto r = parsed(xml, { .max_base_bytes = 5000, .base_iri = "http://e/" });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_base_too_long);
		CHECK(error_attr(r.report(), label::limit) == 5000);
		CHECK(read_options{}.max_base_bytes == 16777216);
	}

	TEST_CASE("elements in one namespace share one name node") {
		const std::string iri = "http://e/" + std::string(10000, 'n');
		std::string xml = "<p:r xmlns:p=\"" + iri + "\">";
		for (int i = 0; i < 2000; ++i) xml += "<p:a/>";
		xml += "</p:r>";
		auto r = parsed(xml);
		REQUIRE(r.has_value());
		const auto kids = elements_of(root_of(r.value()));
		REQUIRE(kids.size() == 2000);
		const tref first = tree::get(kids[0]).left_child();
		bool shared = true;
		for (tref k : kids) shared = shared && tree::get(k).left_child() == first;
		CHECK(shared);
		CHECK(namespace_iri(kids[1999]) == iri);
	}

	TEST_CASE("a deep document with many declarations") {
		const int n = 500;
		auto r = parsed(deep_document(n, true), { .base_iri = "http://e/" });
		REQUIRE(r.has_value());
		tref el = root_of(r.value());
		bool names = true;
		for (int i = 0; i < n; ++i) {
			names = names && namespace_iri(el) == "u" + std::to_string(i);
			if (i + 1 < n) el = elements_of(el)[0];
		}
		CHECK(names);
		CHECK(base_of(el).size() == std::string("http://e/").size() + 2 * n);
		std::string same;
		for (int i = 0; i < n; ++i)
			same += "<p:e xmlns:p=\"u" + std::to_string(i) + "\">";
		for (int i = 0; i < n; ++i) same += "</p:e>";
		auto s = parsed(same);
		REQUIRE(s.has_value());
		tref e = root_of(s.value());
		for (int i = 1; i < n; ++i) e = elements_of(e)[0];
		CHECK(namespace_iri(e) == "u" + std::to_string(n - 1));
	}

	TEST_CASE("measure: 10000 levels with declarations" * doctest::skip()) {
		auto r = parsed(deep_document(10000, false));
		REQUIRE(r.has_value());
	}

	TEST_CASE("measure: 10000 levels with declarations and bases, no limit"
			* doctest::skip()) {
		auto r = parsed(deep_document(10000, true),
			{ .max_base_bytes = 0, .base_iri = "http://e/" });
		REQUIRE(r.has_value());
	}

	TEST_CASE("measure: 10000 levels with bases and the default limit"
			* doctest::skip()) {
		auto r = parsed(deep_document(10000, true), { .base_iri = "http://e/" });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
	}

	// The read options carry no measure options of the parser, so the case
	// runs the steps of tree::get() itself and times each one.
	TEST_CASE("measure: xml_read_file of TAU_XML_MEASURE_FILE"
			* doctest::skip()) {
		const char* path = std::getenv("TAU_XML_MEASURE_FILE");
		if (path == nullptr) return;
		std::ifstream f(path, std::ios::binary);
		REQUIRE(f.good());
		std::stringstream ss;
		ss << f.rdbuf();
		const std::string text = ss.str();
		const read_options opts = merge_xml_read_options({});
		namespace xd = idni::format::xml::detail;
		xd::source_map source;
		std::string normalized;
		if (text.find('\r') != std::string::npos) {
			normalized = xd::normalize_line_ends(text, source);
			source.text = normalized;
		} else source.text = text;
		auto& p = xml_parser::instance();
		auto po = xd::read_parse_options(p, opts);
		po.measure_scopes = po.measure_counters = true;
		measures::timer parse_t(true), shape_t(true), from_t(true),
			read_t(true);
		parse_t.start();
		auto r = p.parse(source.text.data(), source.text.size(), po);
		const double parse_ms = parse_t.stop();
		REQUIRE(r.found);
		std::ostringstream rep;
		r.report().print(rep);
		shape_t.start();
		const auto shaped = r.get_shaped_tree2();
		const double shape_ms = shape_t.stop();
		from_t.start();
		auto x = tree::from_parse(parse_tree::get(shaped), source, opts);
		const double from_ms = from_t.stop();
		REQUIRE(x.has_value());
		size_t nodes = 0;
		std::vector<tref> todo{ x.value() };
		while (!todo.empty()) {
			const tref n = todo.back();
			todo.pop_back();
			++nodes;
			for (tref c : tree::get(n).children()) todo.push_back(c);
		}
		read_t.start();
		auto whole = read(text);
		const double read_ms = read_t.stop();
		REQUIRE(whole.has_value());
		std::cout << "bytes: " << text.size() << "\nparse ms: " << parse_ms
			<< "\nget_shaped_tree2 ms: " << shape_ms
			<< "\nfrom_parse ms: " << from_ms << "\nnodes: " << nodes
			<< "\nread ms: " << read_ms << "\nparse report:\n" << rep.str();
	}

	// The resolve loop of an RDF/XML reader, which repeats references, so the
	// measure compares the cache of base_chain off and on.
	TEST_CASE("measure: resolve the RDF IRIs of TAU_XML_MEASURE_FILE"
			* doctest::skip()) {
		const char* path = std::getenv("TAU_XML_MEASURE_FILE");
		if (path == nullptr) return;
		const char* cache = std::getenv("TAU_XML_BASE_CACHE");
		const bool cached = cache != nullptr && std::string_view(cache) == "1";
		std::ifstream f(path, std::ios::binary);
		REQUIRE(f.good());
		std::stringstream ss;
		ss << f.rdbuf();
		auto r = read(ss.str());
		REQUIRE(r.has_value());
		std::unordered_map<std::string, format::iri::base_chain> chains;
		size_t refs = 0, resolved = 0;
		std::vector<tref> todo{ root_of(r.value()) };
		while (!todo.empty()) {
			const tref el = todo.back();
			todo.pop_back();
			for (tref c : elements_of(el)) todo.push_back(c);
			const auto b = base_iri(el);
			if (!b) continue;
			auto it = chains.find(std::string(*b));
			if (it == chains.end()) {
				format::iri::base_chain c;
				if (!cached) c.disable_cache();
				REQUIRE(c.set(*b).has_value());
				it = chains.emplace(std::string(*b), std::move(c)).first;
			}
			for_each_attribute(el, [&](tref a) {
				const std::string& name = tree::get(a).get_string();
				std::string ref;
				if (name == "rdf:about" || name == "rdf:resource"
						|| name == "rdf:datatype")
					ref = child_text(a);
				else if (name == "rdf:ID") ref = "#" + child_text(a);
				else return;
				++refs;
				if (it->second.resolve(ref).has_value()) ++resolved;
			});
		}
		size_t entries = 0;
		for (const auto& [_, c] : chains) entries += c.cache_size();
		std::cout << "cache: " << (cached ? "on" : "off") << "\nbases: "
			<< chains.size() << "\nreferences: " << refs << "\nresolved: "
			<< resolved << "\ncache entries: " << entries << "\n";
		CHECK(resolved == refs);
	}
}

TEST_SUITE("xml entity markup") {
	static bool has_element_child(tref el, std::string_view qname) {
		for (tref c : tree::get(el).children()) {
			if (!is(c, xml_parser::element)) continue;
			if (tree::get(c).get_string() == qname) return true;
		}
		return false;
	}

	TEST_CASE("an element from an entity") {
		auto r = parsed(doc("<!ENTITY e \"<b/>\">", "<r>&e;</r>"));
		REQUIRE(r.has_value());
		CHECK(has_element_child(root_element(r.value()).get(), "b"));
	}

	TEST_CASE("a nested entity with markup") {
		auto r = parsed(doc("<!ENTITY a \"x&b;y\"><!ENTITY b \"<i/>\">",
			"<r>&a;</r>"));
		REQUIRE(r.has_value());
		const tref root = root_element(r.value()).get();
		CHECK(text_of(r.value()).find('x') != std::string::npos);
		CHECK(has_element_child(root, "i"));
	}

	TEST_CASE("a cycle through markup") {
		auto r = parsed(doc("<!ENTITY a \"<t>&b;</t>\"><!ENTITY b \"<t>&a;</t>\">",
			"<r>&a;</r>"));
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_entity_cycle);
		CHECK(error_attr(r.report(), label::line) == 2);
		CHECK(error_attr(r.report(), label::col) == 4);
		CHECK(r.report().error_text_attr(label::name) == "a");
	}

	TEST_CASE("depth counts elements from entity markup") {
		auto r = parsed(doc("<!ENTITY e \"<a><b/></a>\">", "<r>&e;</r>"),
			{ .max_depth = 2 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_too_deep);
		CHECK(error_attr(r.report(), label::depth) == 3);
	}

	TEST_CASE("expansion limit counts entity markup bytes") {
		auto r = parsed(doc("<!ENTITY e \"<b x='1234567890'/>\">",
			"<r>&e;</r>"), { .max_entity_expansion = 10 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_entity_expansion_too_long);
		CHECK(error_attr(r.report(), label::line) == 2);
		CHECK(error_attr(r.report(), label::col) == 4);
	}

	TEST_CASE("markup in an attribute entity value is rejected") {
		auto r = parsed(doc("<!ENTITY e \"<b/>\">", "<r a=\"&e;\"/>"));
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_lt_in_attribute_entity);
	}

	TEST_CASE("deep entity chain hits expansion limit without overflow") {
		std::string decls;
		for (int i = 0; i < 5000; ++i)
			decls += "<!ENTITY e" + std::to_string(i) + " \"&e"
				+ std::to_string(i + 1) + ";\">";
		decls += "<!ENTITY e5000 \"xy\">";
		auto r = parsed(doc(decls, "<r>&e0;</r>"),
			{ .max_entity_expansion = 64 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
	}

	// The text and element children of an element, as "text:x" or "el:b".
	static std::vector<std::string> content_of(tref el) {
		std::vector<std::string> v;
		for (tref c : tree::get(el).children()) {
			const tree& t = tree::get(c);
			if (t.is(xml_parser::char_data)) v.push_back("text:" + t.get_string());
			else if (t.is(xml_parser::element))
				v.push_back("el:" + t.get_string());
			else if (t.is(xml_parser::cdsect))
				v.push_back("cdata:" + t.get_string());
			else if (t.is(xml_parser::comment))
				v.push_back("comment:" + t.get_string());
		}
		return v;
	}

	static std::string markup_chain(size_t n) {
		std::string d;
		for (size_t i = 0; i < n; ++i)
			d += "<!ENTITY a" + std::to_string(i) + " \"<t>&a"
				+ std::to_string(i + 1) + ";</t>\">";
		d += "<!ENTITY a" + std::to_string(n) + " \"<t/>\">";
		return d;
	}

	TEST_CASE("deep markup entity chain stops at the depth limit") {
		auto r = parsed(doc(markup_chain(3000), "<r>&a0;</r>"),
			{ .max_depth = 50 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_too_deep);
		CHECK(error_attr(r.report(), label::depth) == 51);
		CHECK(error_attr(r.report(), label::line) == 2);
		CHECK(error_attr(r.report(), label::col) == 4);
	}

	TEST_CASE("deep markup entity chain stops at the expansion limit") {
		auto r = parsed(doc(markup_chain(3000), "<r>&a0;</r>"),
			{ .max_entity_expansion = 1000 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_entity_expansion_too_long);
	}

	TEST_CASE("text around markup in an entity stays in order") {
		auto r = parsed(doc("<!ENTITY e \"x<b/>y\">", "<r>&e;</r>"));
		REQUIRE(r.has_value());
		CHECK(content_of(root_element(r.value()).get())
			== std::vector<std::string>{ "text:x", "el:b", "text:y" });
		auto n = parsed(doc("<!ENTITY t \"z\"><!ENTITY e \"x&t;<b/>y\">",
			"<r>&e;</r>"));
		REQUIRE(n.has_value());
		CHECK(content_of(root_element(n.value()).get())
			== std::vector<std::string>{ "text:xz", "el:b", "text:y" });
		auto d = parsed(doc("<!ENTITY e \"<b/>\">", "<r>a&e;c</r>"));
		REQUIRE(d.has_value());
		CHECK(content_of(root_element(d.value()).get())
			== std::vector<std::string>{ "text:a", "el:b", "text:c" });
	}

	TEST_CASE("depth counts entity elements one time") {
		auto r = parsed(doc("<!ENTITY e \"<a><b/></a>\">", "<r>&e;</r>"),
			{ .max_depth = 3 });
		CHECK(r.has_value());
	}

	TEST_CASE("an error after a nested inclusion points at the reference") {
		auto r = parsed(doc("<!ENTITY x \"<t>&y;<u><v/></u></t>\">"
			"<!ENTITY y \"<w/>\">", "<r>&x;</r>"), { .max_depth = 3 });
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_too_deep);
		CHECK(error_attr(r.report(), label::depth) == 4);
		CHECK(error_attr(r.report(), label::line) == 2);
		CHECK(error_attr(r.report(), label::col) == 4);
	}

	TEST_CASE("one markup entity in two namespace contexts") {
		auto r = parsed(doc("<!ENTITY p \"<p:t/>\">",
			"<r><x xmlns:p=\"urn:1\">&p;</x><y xmlns:p=\"urn:2\">&p;</y></r>"));
		REQUIRE(r.has_value());
		const auto kids = elements_of(root_element(r.value()).get());
		REQUIRE(kids.size() == 2);
		const auto t1 = elements_of(kids[0]);
		const auto t2 = elements_of(kids[1]);
		REQUIRE(t1.size() == 1);
		REQUIRE(t2.size() == 1);
		CHECK(namespace_iri(t1[0]) == "urn:1");
		CHECK(namespace_iri(t2[0]) == "urn:2");
	}

	TEST_CASE("malformed markup after a markup entity is rejected") {
		const std::string decls =
			"<!ENTITY good \"<b/>\"><!ENTITY bad \"<i>\"><!ENTITY t \"a&bad;\">";
		auto r = parsed(doc(decls, "<r>&good;&bad;</r>"));
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_entity_markup);
		CHECK(r.report().error_text_attr(label::name) == "bad");
		CHECK(error_attr(r.report(), label::line) == 2);
		CHECK(error_attr(r.report(), label::col) == 10);
		auto n = parsed(doc(decls, "<r>&good;&t;</r>"));
		REQUIRE_FALSE(n.has_value());
		CHECK(n.report().first_error_message()
			== parser_strings::messages::xml_entity_markup);
		CHECK(n.report().error_text_attr(label::name) == "bad");
		CHECK(error_attr(n.report(), label::line) == 2);
		CHECK(error_attr(n.report(), label::col) == 10);
	}

	TEST_CASE("CDATA and comments in entity markup keep their text") {
		auto c = parsed(doc("<!ENTITY e \"<![CDATA[x]]>\">", "<r>&e;</r>"));
		REQUIRE(c.has_value());
		CHECK(content_of(root_element(c.value()).get())
			== std::vector<std::string>{ "cdata:x" });
		auto a = parsed(doc("<!ENTITY e \"<![CDATA[&#38;]]>\">", "<r>&e;</r>"));
		REQUIRE(a.has_value());
		CHECK(content_of(root_element(a.value()).get())
			== std::vector<std::string>{ "cdata:&" });
		auto m = parsed(doc("<!ENTITY e \"<!-- &#38; -->\">", "<r>&e;</r>"),
			{ .keep_comments = true });
		REQUIRE(m.has_value());
		CHECK(content_of(root_element(m.value()).get())
			== std::vector<std::string>{ "comment: & " });
	}

	TEST_CASE("a CDATA end in entity text is rejected") {
		auto t = parsed(doc("<!ENTITY e \"a]]>b\">", "<r>&e;</r>"));
		REQUIRE_FALSE(t.has_value());
		CHECK(t.report().first_error_message()
			== parser_strings::messages::xml_cdata_end_in_text);
		auto m = parsed(doc("<!ENTITY e \"<b>]]></b>\">", "<r>&e;</r>"));
		REQUIRE_FALSE(m.has_value());
		CHECK(m.report().first_error_message()
			== parser_strings::messages::xml_cdata_end_in_text);
		CHECK(error_attr(m.report(), label::line) == 2);
		CHECK(error_attr(m.report(), label::col) == 4);
	}

	TEST_CASE("branching entity chain stops at the expansion limit at once") {
		std::string decls = "<!ENTITY e0 \"x\">";
		for (int i = 1; i <= 30; ++i) {
			const std::string prev = "&e" + std::to_string(i - 1) + ";";
			decls += "<!ENTITY e" + std::to_string(i) + " \"" + prev + prev
				+ "\">";
		}
		const auto start = std::chrono::steady_clock::now();
		auto r = parsed(doc(decls, "<r>&e30;</r>"),
			{ .max_entity_expansion = 1 });
		const auto took = std::chrono::steady_clock::now() - start;
		REQUIRE_FALSE(r.has_value());
		CHECK(r.report().first_error_code() == diagnostics::code::out_of_range);
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_entity_expansion_too_long);
		CHECK(took < std::chrono::seconds(1));
	}
}

TEST_SUITE("xml exclusive canonicalization") {
	static std::string c14n_of(std::string_view xml, tref el = nullptr) {
		auto r = read(xml);
		REQUIRE(r.has_value());
		if (el == nullptr) {
			for (tref c : tree::get(r->root).children())
				if (is(c, xml_parser::element)) {
					el = c;
					break;
				}
		}
		REQUIRE(el != nullptr);
		return exclusive_canonical(el);
	}

	TEST_CASE("exclusive example elem2 from the recommendation") {
		const std::string xml =
			"<n0:local xmlns:n0=\"foo:bar\" xmlns:n3=\"ftp://example.org\">"
			"<n1:elem2 xmlns:n1=\"http://example.net\" xml:lang=\"en\">"
			"<n3:stuff xmlns:n3=\"ftp://example.org\"/>"
			"</n1:elem2></n0:local>";
		auto d = read(xml);
		REQUIRE(d.has_value());
		const tref elem2 = elements_of(root_of(d.value()))[0];
		const std::string got = exclusive_canonical(elem2);
		CHECK(got == "<n1:elem2 xmlns:n1=\"http://example.net\" "
			"xml:lang=\"en\"><n3:stuff xmlns:n3=\"ftp://example.org\">"
			"</n3:stuff></n1:elem2>");
	}

	TEST_CASE("exclusive example elem1 from the recommendation") {
		const std::string xml =
			"<n1:elem1 xmlns:n1=\"http://b.example\">\n       content\n   "
			"</n1:elem1>";
		CHECK(c14n_of(xml) == "<n1:elem1 xmlns:n1=\"http://b.example\">"
			"\n       content\n   </n1:elem1>");
	}

	TEST_CASE("default namespace and a nested prefix") {
		const std::string xml =
			"<r xmlns=\"http://u/\"><p:c xmlns:p=\"http://v/\"/></r>";
		auto d = read(xml);
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		CHECK(exclusive_canonical(r)
			== "<r xmlns=\"http://u/\"><p:c xmlns:p=\"http://v/\">"
			"</p:c></r>");
	}

	TEST_CASE("unprefixed child keeps the inherited default namespace") {
		CHECK(c14n_of("<r xmlns=\"urn:r\"><c/></r>")
			== "<r xmlns=\"urn:r\"><c></c></r>");
	}

	TEST_CASE("content only keeps an inclusive prefix of the element") {
		auto d = read("<r xmlns:p=\"urn:p\"><c/></r>");
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		c14n_options o;
		o.whole_element = false;
		o.inclusive_prefixes = { "p" };
		CHECK(exclusive_canonical(r, o) == "<c xmlns:p=\"urn:p\"></c>");
		o.inclusive_prefixes = { "#default" };
		CHECK(exclusive_canonical(r, o) == "<c></c>");
	}

	TEST_CASE("content only keeps the inclusive default of the element") {
		auto d = read("<r xmlns=\"urn:r\" xmlns:p=\"urn:p\"><p:c/></r>");
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		c14n_options o;
		o.whole_element = false;
		o.inclusive_prefixes = { "#default" };
		CHECK(exclusive_canonical(r, o)
			== "<p:c xmlns=\"urn:r\" xmlns:p=\"urn:p\"></p:c>");
	}

	TEST_CASE("character and attribute value escapes") {
		const std::string xml =
			"<r a=\"&#x9;&#xA;&#xD;\" b=\"&quot;\">"
			"\t&amp;&lt;&gt;&#xD;</r>";
		auto d = read(xml);
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		CHECK(exclusive_canonical(r)
			== "<r a=\"&#x9;&#xA;&#xD;\" b=\"&quot;\">"
			"\t&amp;&lt;&gt;&#xD;</r>");
	}

	TEST_CASE("xml:lang on the literal element") {
		const std::string xml =
			"<lit xml:lang=\"en\" xmlns=\"http://lit/\"><x/></lit>";
		auto d = read(xml);
		REQUIRE(d.has_value());
		const tref lit = root_of(d.value());
		const std::string got = exclusive_canonical(lit);
		CHECK(got.find("xml:lang=\"en\"") != std::string::npos);
		CHECK(got.find("<lit ") == 0);
	}

	TEST_CASE("RDF parseType Literal inner XML from section 7.2.17") {
		const std::string xml =
			"<a:Box required=\"true\" xmlns:a=\"http://example.org/a#\">"
			"<a:widget size=\"10\" />"
			"<a:grommit id=\"23\" />"
			"</a:Box>";
		auto d = read(xml);
		REQUIRE(d.has_value());
		const tref box = root_of(d.value());
		const std::string got = exclusive_canonical(box);
		CHECK(got.find("xmlns:a=\"http://example.org/a#\"") != std::string::npos);
		CHECK(got.find("required=\"true\"") != std::string::npos);
		CHECK(got.find("<a:widget") != std::string::npos);
		CHECK(got.find("<a:grommit") != std::string::npos);
		CHECK(got.find("/>") == std::string::npos);
	}

	TEST_CASE("content only without the outer element") {
		const std::string xml = "<r><a/><b/></r>";
		auto d = read(xml);
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		c14n_options o;
		o.whole_element = false;
		CHECK(exclusive_canonical(r, o) == "<a></a><b></b>");
	}

	TEST_CASE("sibling elements restore namespace context on close") {
		const std::string xml =
			"<r><p:a xmlns:p=\"urn:p\"/><p:b xmlns:p=\"urn:p\"/></r>";
		CHECK(c14n_of(xml) == "<r><p:a xmlns:p=\"urn:p\"></p:a>"
			"<p:b xmlns:p=\"urn:p\"></p:b></r>");
	}

	TEST_CASE("inclusive PrefixList uses inherited namespace bindings") {
		const std::string xml = "<r xmlns:p=\"urn:p\"><c/></r>";
		auto d = read(xml);
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		const tref c = elements_of(r)[0];
		c14n_options o;
		o.inclusive_prefixes = { "p" };
		o.namespace_context = r;
		CHECK(exclusive_canonical(c, o) == "<c xmlns:p=\"urn:p\"></c>");
	}

	TEST_CASE("inclusive PrefixList skips unknown prefixes") {
		const std::string xml = "<r><c/></r>";
		auto d = read(xml);
		REQUIRE(d.has_value());
		const tref c = elements_of(root_of(d.value()))[0];
		c14n_options o;
		o.inclusive_prefixes = { "missing" };
		CHECK(exclusive_canonical(c, o) == "<c></c>");
	}

	TEST_CASE("namespace declarations sort by prefix not URI") {
		const std::string xml =
			"<r xmlns:a=\"urn:z\" xmlns:b=\"urn:a\" a:x=\"1\" b:y=\"2\"/>";
		CHECK(c14n_of(xml) == "<r xmlns:a=\"urn:z\" xmlns:b=\"urn:a\" "
			"b:y=\"2\" a:x=\"1\"></r>");
	}

	TEST_CASE("unprefixed attribute does not add xmlns empty") {
		const std::string xml =
			"<r xmlns=\"urn:r\"><p:c xmlns:p=\"urn:p\" a=\"v\"/></r>";
		CHECK(c14n_of(xml) == "<r xmlns=\"urn:r\"><p:c xmlns:p=\"urn:p\" "
			"a=\"v\"></p:c></r>");
	}

	TEST_CASE("processing instruction serialized without comment option") {
		auto d = read("<r><?p data?></r>", { .keep_comments = true });
		REQUIRE(d.has_value());
		const tref r = root_of(d.value());
		c14n_options o;
		o.with_comments = false;
		CHECK(exclusive_canonical(r, o) == "<r><?p data?></r>");
	}
}

TEST_SUITE("xml read builds the shaped tree") {
	// A read with no shaping in the build makes the raw tree and a shaped
	// copy, as a parse and a shaping of a text of the same form do.
	TEST_CASE("a read adds fewer store nodes than a parse and a shaping") {
		using ptree = xml_parser::tree;
		ptree::gc_pause pause;
		auto entries = [] { return ptree::store_stats().entries; };
		const std::string a =
			"<qread x=\"1\">\n  <qitem>alpha beta</qitem>\n</qread>\n";
		const std::string b =
			"<zdone y=\"2\">\n  <zpart>gamma delt</zpart>\n</zdone>\n";
		size_t before = entries();
		REQUIRE(read(a).has_value());
		const size_t by_read = entries() - before;
		auto& p = xml_parser::instance();
		before = entries();
		auto r = p.parse(b.data(), b.size());
		REQUIRE(r.found);
		REQUIRE(r.get_shaped_tree2() != nullptr);
		const size_t by_parse = entries() - before;
		CAPTURE(by_read);
		CAPTURE(by_parse);
		CHECK(by_read < by_parse);
	}
}
