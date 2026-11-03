// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "format/xml/xml.h"
#include "format/xml/xml_options.h"
#include "parser_strings.h"
#include "utility/options.h"

#include <fstream>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using namespace idni;
using namespace idni::format::xml;
using label = parser_strings::label;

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

static const tree& root_element(const document& d) {
	for (tref c : tree::get(d.root).children())
		if (tree::get(c).is(xml_parser::element))
			return tree::get(c);
	FAIL("no root element");
	__builtin_unreachable();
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

	TEST_CASE("general entity stays literal in slice 1") {
		auto r = parsed("<!DOCTYPE d [<!ENTITY e \"v\">]><t>&e;</t>");
		REQUIRE(r.has_value());
		bool ok = false;
		for (tref c : root_element(r.value()).children())
			if (tree::get(c).is(xml_parser::char_data)
					&& tree::get(c).get_string() == "&e;")
				ok = true;
		CHECK(ok);
	}

	TEST_CASE("duplicate entity declaration") {
		auto r = parsed(
			"<!DOCTYPE d [<!ENTITY e \"a\"><!ENTITY e \"b\">]><d/>");
		REQUIRE_FALSE(r.has_value());
		require_line_col(r.report());
		CHECK(r.report().first_error_message()
			== parser_strings::messages::xml_duplicate_entity);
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
#ifdef PROJECT_SOURCE_DIR
		const std::string path = std::string(PROJECT_SOURCE_DIR)
			+ "/tests/data/xml/rdf_mini.xml";
#else
		const std::string path = "tests/data/xml/rdf_mini.xml";
#endif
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
		// reset_option() keeps given() true, and a given 0 would remove
		// the max_depth of the later tests. So the test uses its own repository.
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
		for (tref c : root_element(r.value()).children())
			parts.push_back(tree::get(c).get_string());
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
