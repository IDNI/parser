// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TGF__PARSER_GEN_H__
#define __IDNI__PARSER__TGF__PARSER_GEN_H__
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string_view>
#include <cmath>
#include "parser.h"
#include "grammar_inspector.h"
#include "utility/escapes.h"
#include "utility/filesystem.h"
#include "generator_names.h"
#include "ast_gen.h"

namespace idni {

// A generated source is pure ASCII: a compiler reads a source with no
// charset option in its own code page, so a byte from 0x80 up breaks it.

/// The body of a C++ narrow string literal of @p bytes. Each byte from 0x80
/// up is an octal escape, so the literal keeps the bytes in each code page.
inline std::string cpp_string_body(std::string_view bytes) {
	std::string out;
	for (const char c : escapes::encode(bytes, escapes::c_like)) {
		const auto b = static_cast<unsigned char>(c);
		if (b < 0x80) { out += c; continue; }
		char tmp[8];
		std::snprintf(tmp, sizeof tmp, "\\%03o", b);
		out += tmp;
	}
	return out;
}

/// The text of a C++ comment: each code point from U+0080 up is a tgf
/// escape, and each byte that starts no code point is a `\xHH` escape.
inline std::string ascii_comment(std::string_view text) {
	std::string out;
	char tmp[16];
	for (size_t at = 0; at < text.size(); ) {
		const auto b = static_cast<unsigned char>(text[at]);
		if (b < 0x80) { out += text[at++]; continue; }
		if (auto cp = escapes::next_code_point(text, at))
			std::snprintf(tmp, sizeof tmp, *cp <= 0xFFFF
				? "\\u%04X" : "\\U%08X", static_cast<unsigned>(*cp));
		else std::snprintf(tmp, sizeof tmp, "\\x%02X", b), ++at;
		out += tmp;
	}
	return out;
}

/// The C++ character constant of the terminal @p ch, with the prefix @p U.
template <typename T>
std::string cpp_char_constant(T ch, const std::string& U) {
	const char32_t cp = detail::code_point_of(ch);
	std::string body;
	switch (cp) {
	case 0:    body = "\\0";  break;
	case '\r': body = "\\r";  break;
	case '\n': body = "\\n";  break;
	case '\t': body = "\\t";  break;
	case '\\': body = "\\\\"; break;
	case '\'': body = "\\'";  break;
	default:
		if (cp < 0x20 || cp >= 0x7F) {
			char tmp[16];
			std::snprintf(tmp, sizeof tmp, "\\x%X",
				static_cast<unsigned>(cp));
			body = tmp;
		} else body = static_cast<char>(cp);
	}
	return U + "'" + body + "'";
}

struct parser_gen_options {
	std::string output_dir                       = "";
	std::string output                           = "";
	std::string name                             = "";
	std::string ns                               = "";
	std::string char_type                        = "char";
	std::string terminal_type                    = "char";
	std::string decoder                          = "";
	std::string encoder                          = "";
	// true sets the char type char, the terminal type char32_t and an
	// empty decoder and encoder to the utf8 recoders
	bool utf8                                    = false;
	// false emits productions() into a companion .cpp instead of the header
	bool header_only                             = true;
	// true adds a matcher() member built on idni::treemr::matcher_for
	bool treemr                                  = false;
	// true writes NAME_builders.generated.h with a make_ function for each
	// rule, from the rule descriptions of the grammar
	bool builders                                = false;
	// true writes NAME_ast.generated.h with a typed read view for each
	// rule, from the rule descriptions of the grammar
	bool ast                                     = false;
	// true writes NAME_printer.generated.h with the rule descriptions of
	// the grammar and a tree_printer of its shaped trees
	bool printer                                 = false;
};

/// The text of the builder header of a grammar with rule descriptions.
template <typename C, typename T>
struct builders_writer {
	using element     = rule_element<C, T>;
	using alternative = rule_alternative<C, T>;
	using form        = typename element::form;
	struct param { std::string type, name; };
	/// The reason that a rule or an alternative gets no function
	enum class gap { none, negation, label };

	const grammar<C, T>& g;
	const char_class_fns<T>& cc;
	const std::vector<std::string>& enum_names;
	const std::string& U;
	const std::string& parser;
	const std::string& ns;
	gap why = gap::none;
	size_t depth = 0;
	generator_names names = {};

	std::set<std::string> reserved_names() const {
		std::set<std::string> seed = {
			"ch_", "support_", "tref", "trefs", "terminal_type",
			"alt", "std", "shaped", "assert", "child", parser,
			parser + "_builders", parser + "_data",
			parser + "_nonterminals" };
		for (size_t b = 0, e = 0; b <= ns.size(); b = e + 2) {
			e = std::min(ns.find("::", b), ns.size());
			if (e > b) seed.insert(ns.substr(b, e - b));
		}
		return seed;
	}

	// the parser class also has members such as add and item
	std::string nt(size_t n) const {
		return parser + "_nonterminals::" + enum_names[n];
	}
	// a rule of the text stays a rule, also when the load derives a class
	bool is_class(const element& e) const {
		return e.f == form::symbol && e.sym.nt() && cc.is_fn(e.sym.n())
			&& !g.descriptions()->contains(e.sym.n());
	}
	bool is_rule(const element& e) const {
		return e.f == form::symbol && e.sym.nt() && !is_class(e);
	}
	/// Alternatives that each hold one rule symbol take one tref
	bool is_choice(const std::vector<alternative>& alts) const {
		for (const auto& a : alts)
			if (a.conjunction || a.elements.size() != 1
				|| !is_rule(a.elements[0])) return false;
		return true;
	}
	std::string ids(const std::vector<alternative>& alts) const {
		std::string s;
		for (const auto& a : alts)
			s += (s.empty() ? "" : ", ") + nt(a.elements[0].sym.n());
		return s;
	}
	static std::string packed(const std::vector<param>& ps) {
		if (ps.size() == 1) return ps[0].type;
		std::string s = "std::tuple<";
		for (size_t i = 0; i != ps.size(); ++i)
			s += (i ? ", " : "") + ps[i].type;
		return s + ">";
	}
	/// The parameters of a body: one alternative or a choice
	bool body(const std::vector<alternative>& alts, std::vector<param>& out) {
		if (alts.size() == 1 && !alts[0].conjunction)
			return params(alts[0].elements, out);
		if (is_choice(alts)) return out.push_back({ "tref", "" }), true;
		if (why == gap::none) why = gap::label;
		for (const auto& a : alts) if (a.conjunction) why = gap::negation;
		return false;
	}
	bool params(const std::vector<element>& es, std::vector<param>& out) {
		for (const auto& e : es) if (!params(e, out)) return false;
		return true;
	}
	bool params(const element& e, std::vector<param>& out) {
		std::vector<param> in;
		switch (e.f) {
		case form::terminal: case form::lookahead: return true;
		case form::negation: why = gap::negation; return false;
		case form::symbol:
			if (!e.sym.nt()) return true;
			if (is_class(e)) {
				if (cc.is_eof_fn(e.sym.n()))
					return why = gap::negation, false;
				out.push_back({ "terminal_type", enum_names[e.sym.n()] });
			} else out.push_back({ "tref", enum_names[e.sym.n()] });
			return true;
		case form::group:
			if (e.alts.size() == 1 && !e.alts[0].conjunction)
				return params(e.alts[0].elements, out);
			if (!body(e.alts, in)) return false;
			return out.push_back({ "tref", "" }), true;
		case form::optional:
			if (!body(e.alts, in)) return false;
			out.push_back({ in.empty() ? "bool"
				: "std::optional<" + packed(in) + ">", "" });
			return true;
		case form::repeat:
			if (!body(e.alts, in)) return false;
			out.push_back({ in.empty() ? "std::size_t"
				: "std::vector<" + packed(in) + ">", "" });
			return true;
		}
		return false;
	}
	std::string indent() const { return std::string(depth + 1, '\t'); }
	std::string fail_return(const std::string& why_text) const {
		return indent() + "\tassert(false && \"" + why_text + "\");\n"
			+ indent() + "\treturn nullptr;\n";
	}
	/// The code of a body with the expressions @p args of its parameters
	void emit_body(const std::vector<alternative>& alts,
		const std::vector<std::string>& args, std::string& code,
		bool choice = false)
	{
		if (alts.size() == 1 && !choice) {
			size_t ai = 0;
			emit(alts[0].elements, args, ai, code);
			return;
		}
		code += indent() + "if (!support_::is_one_of(" + args[0] + ", { "
			+ ids(alts) + " })) {\n" + fail_return("a wrong node kind")
			+ indent() + "}\n" + indent() + "ch_.push_back(" + args[0]
			+ ");\n";
	}
	/// The expressions of the parameters of a body in @p a
	std::vector<std::string> unpack(const std::vector<alternative>& alts,
		const std::string& a)
	{
		std::vector<param> in;
		body(alts, in);
		if (in.size() == 1) return { a };
		std::vector<std::string> r;
		for (size_t i = 0; i != in.size(); ++i)
			r.push_back("std::get<" + std::to_string(i) + ">(" + a + ")");
		return r;
	}
	void emit(const std::vector<element>& es,
		const std::vector<std::string>& args, size_t& ai, std::string& code)
	{
		for (const auto& e : es) emit(e, args, ai, code);
	}
	void emit(const element& e, const std::vector<std::string>& args,
		size_t& ai, std::string& code)
	{
		const std::string in = indent();
		std::vector<param> inner;
		switch (e.f) {
		case form::terminal:
			for (const auto& l : e.text)
				code += in + "ch_.push_back(support_::leaf("
					+ cpp_char_constant(l.t(), U) + "));\n";
			return;
		case form::lookahead: case form::negation: return;
		case form::symbol:
			if (!e.sym.nt()) return;
			if (is_class(e)) code += in + "ch_.push_back(support_::cls("
				+ nt(e.sym.n()) + ", " + args[ai++] + "));\n";
			else code += in + "ch_.push_back(" + args[ai++] + ");\n";
			return;
		case form::group:
			if (e.alts.size() == 1) emit(e.alts[0].elements, args, ai, code);
			else emit_body(e.alts, { args[ai++] }, code);
			return;
		case form::optional: {
			const std::string a = args[ai++];
			body(e.alts, inner);
			code += in + "if (" + a + ") {\n";
			++depth;
			emit_body(e.alts, inner.empty() ? std::vector<std::string>{}
				: unpack(e.alts, "(*" + a + ")"), code);
			--depth;
			code += in + "}\n";
			return;
		}
		case form::repeat: {
			const std::string a = args[ai++];
			const std::string x = names.take("x" + std::to_string(depth));
			body(e.alts, inner);
			if (e.min) code += in + "if (" + a + (inner.empty() ? " == 0"
				: ".empty()") + ") {\n" + fail_return(
				"a repeat needs one item") + in + "}\n";
			code += in + (inner.empty()
				? "for (std::size_t " + x + " = 0; " + x + " != " + a
					+ "; ++" + x + ") {\n"
				: "for (const auto& " + x + " : " + a + ") {\n");
			++depth;
			emit_body(e.alts, inner.empty() ? std::vector<std::string>{}
				: unpack(e.alts, x), code);
			--depth;
			code += in + "}\n";
			return;
		}
		}
	}
	/// The key of a signature: two scalars convert into each other
	static std::string key(const std::vector<param>& ps) {
		std::string s;
		for (const auto& p : ps) s += (p.type == "bool"
			|| p.type == "std::size_t" || p.type == "terminal_type"
			? std::string("scalar") : p.type) + ",";
		return s;
	}
	/// The overloads of one rule, or false when the rule needs a label
	bool rule(size_t id, const rule_description<C, T>& d,
		std::string& code, idni::diagnostics::report& rep)
	{
		using idni::parser_strings::label;
		using idni::parser_strings::messages;
		const std::string name = enum_names[id];
		struct unit {
			size_t first;
			std::vector<param> ps;
			std::string guard, body;
		};
		std::vector<unit> units;
		std::vector<alternative> merged;
		std::string merged_guard;
		size_t merged_first = 0;
		for (size_t i = 0; i != d.alts.size(); ++i) {
			const auto& a = d.alts[i];
			if (!a.conjunction && a.elements.size() == 1
				&& is_rule(a.elements[0]))
			{
				if (merged.empty()) merged_first = i;
				merged.push_back(a);
				if (!a.guard.empty()) merged_guard += (merged_guard
					.empty() ? "" : ", ") + a.guard;
				continue;
			}
			why = gap::none;
			unit u{ i, {}, a.guard, {} };
			if (a.conjunction) why = gap::negation;
			else params(a.elements, u.ps);
			if (why == gap::label) {
				rep.warning(messages::builders_need_label,
					{{ label::name, name }});
				return false;
			}
			if (why == gap::negation) {
				rep.warning(messages::builders_skip_alternative,
					{{ label::name, name }});
				continue;
			}
			// two parameters of one symbol get their index
			std::map<std::string, size_t> seen;
			for (auto& p : u.ps) if (!p.name.empty()) ++seen[p.name];
			names.reset(reserved_names());
			for (size_t k = 0; k != u.ps.size(); ++k)
				u.ps[k].name = names.take(u.ps[k].name.empty()
					|| seen[u.ps[k].name] > 1
					? (u.ps[k].name.empty() ? "p" : u.ps[k].name + "_")
						+ std::to_string(k)
					: u.ps[k].name);
			std::vector<std::string> args;
			for (const auto& p : u.ps) args.push_back(p.name);
			size_t ai = 0;
			emit(a.elements, args, ai, u.body);
			units.push_back(std::move(u));
		}
		if (!merged.empty()) {
			unit u{ merged_first, { { "tref", "child" } }, merged_guard, {} };
			emit_body(merged, { "child" }, u.body, true);
			units.push_back(std::move(u));
		}
		std::map<std::string, size_t> keys;
		for (const auto& u : units) ++keys[key(u.ps)];
		for (const auto& u : units) {
			if (!u.guard.empty())
				code += "// guard: " + ascii_comment(u.guard) + "\n";
			std::string sig = keys[key(u.ps)] > 1
				? "alt<" + std::to_string(u.first) + ">" : "";
			for (const auto& p : u.ps)
				sig += (sig.empty() ? "" : ", ") + p.type + " " + p.name;
			code += "inline tref make_" + name + "(" + sig + ") {\n"
				"\ttrefs ch_;\n" + u.body
				+ "\treturn support_::node(" + nt(id)
				+ ", std::move(ch_));\n}\n\n";
		}
		return true;
	}
};

/// The builder header of @p g. It includes the parser header of @p opt.
template <typename C, typename T>
std::string builders_header(const grammar<C, T>& g,
	const grammar_inspector<C, T>& gi, const parser_gen_options& opt,
	const std::vector<std::string>& enum_names, const std::string& U,
	const std::string& source, const std::string& guard,
	idni::diagnostics::report& rep)
{
	using idni::parser_strings::label;
	using idni::parser_strings::messages;
	const std::string& p = opt.name;
	builders_writer<C, T> w{ g, gi.cc_fns(), enum_names, U, p, opt.ns };
	std::string fns;
	for (const auto& [id, d] : *g.descriptions()) w.rule(id, d, fns, rep);
	for (const auto& [name, values] : g.opt().dynamic)
		if (auto id = g.get_nts().find(name);
			!id || !g.descriptions()->contains(*id))
				rep.warning(messages::builders_skip_dynamic,
					{{ label::name, to_std_string(name) }});
	std::stringstream os;
	os <<	"// This file is generated from a file " << ascii_comment(source)
		<< " by\n"
		"//       https://github.com/IDNI/parser/src/tgf\n"
		"//\n"
		"#ifndef __" << guard << "_BUILDERS_H__\n"
		"#define __" << guard << "_BUILDERS_H__\n"
		"\n"
		"#include <cassert>\n"
		"#include <cstddef>\n"
		"#include <initializer_list>\n"
		"#include <optional>\n"
		"#include <tuple>\n"
		"#include <utility>\n"
		"#include <vector>\n"
		"#include \"" << opt.output << "\"\n"
		"\n";
	if (opt.ns.size()) os << "namespace " << opt.ns << " {\n\n";
	os <<	"namespace " << p << "_builders {\n"
		"\n"
		"using tref = ::idni::tref;\n"
		"using trefs = ::idni::trefs;\n"
		"using terminal_type = " << p << "_data::terminal_type;\n"
		"\n"
		"// selects one of two overloads with the same parameters\n"
		"template <std::size_t K> struct alt {};\n"
		"\n"
		"namespace support_ {\n"
		"using tree = " << p << "::tree;\n"
		"using pnode = " << p << "::pnode;\n"
		"using symbol = " << p << "::symbol_type;\n"
		"inline pnode value(std::size_t nt) {\n"
		"	return pnode(symbol(nt, &" << p << "_data::nts()), { 0, 0 });\n"
		"}\n"
		"inline tref leaf(terminal_type t) {\n"
		"	return tree::get(pnode(symbol(t), { 0, 0 }));\n"
		"}\n"
		"inline tref node(std::size_t nt, trefs ch) {\n"
		"	return ::idni::tree_builder<tree>(std::move(ch)) | value(nt);\n"
		"}\n"
		"inline tref cls(std::size_t nt, terminal_type t) {\n"
		"	return node(nt, { leaf(t) });\n"
		"}\n"
		"inline bool is_one_of(tref t,\n"
		"	std::initializer_list<std::size_t> ids)\n"
		"{\n"
		"	if (!t || !tree::get(t).value.first.nt()) return false;\n"
		"	for (std::size_t id : ids)\n"
		"		if (tree::get(t).value.first.n() == id) return true;\n"
		"	return false;\n"
		"}\n"
		"} // namespace support_\n"
		"\n"
		"// the tree of a complete root, with the shaping of the grammar\n"
		"inline tref shaped(tref root) {\n"
		"	return " << p << "::shape(root,\n"
		"		" << p << "::instance().get_grammar().opt().shaping);\n"
		"}\n"
		"\n"
		<< fns <<
		"} // namespace " << p << "_builders\n";
	if (opt.ns.size()) os << "\n} // " << opt.ns << " namespace\n";
	os <<	"#endif // __" << guard << "_BUILDERS_H__\n";
	return os.str();
}

/// The rule descriptions of a grammar as C++ data, one function for each
/// rule. Each element takes the helper of its form.
template <typename C, typename T>
struct descriptions_writer {
	using element     = rule_element<C, T>;
	using alternative = rule_alternative<C, T>;
	using form        = typename element::form;

	const std::vector<std::string>& enum_names;
	const std::string& U;

	std::string lit(const idni::lit<C, T>& l) const {
		if (l.nt()) return "N(nt::" + enum_names[l.n()] + ")";
		if (l.is_null()) return "lit_t{}";
		return cpp_char_constant(l.t(), U);
	}
	static const char* form_name(form f) {
		static constexpr const char* names[] = { "symbol", "terminal",
			"group", "optional", "repeat", "lookahead", "negation" };
		return names[static_cast<size_t>(f)];
	}
	std::string elem(const element& e, size_t depth) const {
		if (e.f == form::symbol)
			return "S(" + lit(e.sym) + (e.label ? ", true)" : ")");
		if (e.f == form::terminal) {
			std::string s = "X({";
			for (const auto& l : e.text) s += " " + lit(l) + ",";
			return s + " })";
		}
		return "P(form::" + std::string(form_name(e.f)) + ", "
			+ std::to_string(e.min) + ", " + alts(e.alts, depth + 1) + ")";
	}
	std::string alt(const alternative& a, size_t depth) const {
		std::string s = "A({";
		for (const auto& e : a.elements) s += " " + elem(e, depth) + ",";
		s += " }";
		if (a.conjunction || !a.guard.empty())
			s += a.conjunction ? ", true" : ", false";
		if (!a.guard.empty()) s += ", \"" + escapes::encode(a.guard,
			escapes::c_like) + "\"";
		return s + ")";
	}
	std::string alts(const std::vector<alternative>& as, size_t depth) const {
		const std::string in(depth + 1, '\t');
		std::string s = "{\n";
		for (const auto& a : as) s += in + alt(a, depth) + ",\n";
		return s + std::string(depth, '\t') + "}";
	}
	std::string rule(const std::string& fn, size_t id,
		const rule_description<C, T>& d) const
	{
		return "inline void " + fn + "(descriptions_type& d) {\n"
			"\td[nt::" + enum_names[id] + "] = { " + lit(d.head) + ", "
			+ alts(d.alts, 1) + " };\n}\n\n";
	}
};

/// The printer header of @p g. It includes the parser header of @p opt.
template <typename C, typename T>
std::string printer_header(const grammar<C, T>& g,
	const parser_gen_options& opt,
	const std::vector<std::string>& enum_names, const std::string& U,
	const std::string& source, const std::string& guard)
{
	const std::string& p = opt.name;
	descriptions_writer<C, T> w{ enum_names, U };
	generator_names names;
	names.reset({ "nt", "lit_t", "element", "alternative", "form", "N",
		"S", "X", "P", "A", "d", "state" });
	std::string fns, calls;
	for (const auto& [id, d] : *g.descriptions()) {
		const std::string fn = names.take_plain("describe_"
			+ rule_word(enum_names[id], id));
		fns += w.rule(fn, id, d);
		calls += "\tsupport_::" + fn + "(d);\n";
	}
	std::stringstream os;
	os <<	"// This file is generated from a file " << source << " by\n"
		"//       https://github.com/IDNI/parser/src/tgf\n"
		"//\n"
		"#ifndef __" << guard << "_PRINTER_H__\n"
		"#define __" << guard << "_PRINTER_H__\n"
		"\n"
		"#include <cstddef>\n"
		"#include <cstdint>\n"
		"#include <initializer_list>\n"
		"#include <memory>\n"
		"#include <string>\n"
		"#include <utility>\n"
		"#include <vector>\n"
		"#include \"" << opt.output << "\"\n"
		"#include \"tree_printer.h\"\n"
		"\n";
	if (opt.ns.size()) os << "namespace " << opt.ns << " {\n\n";
	os <<	"namespace " << p << "_printer {\n"
		"\n"
		"using tref = ::idni::tref;\n"
		"using char_type = " << p << "_data::char_type;\n"
		"using terminal_type = " << p << "_data::terminal_type;\n"
		"using descriptions_type =\n"
		"	::idni::rule_descriptions<char_type, terminal_type>;\n"
		"using printer_type = ::idni::tree_printer<char_type, terminal_type>;\n"
		"\n"
		"namespace support_ {\n"
		"using nt = " << p << "_nonterminals;\n"
		"using lit_t = ::idni::lit<char_type, terminal_type>;\n"
		"using element = ::idni::rule_element<char_type, terminal_type>;\n"
		"using alternative = ::idni::rule_alternative<char_type, "
			"terminal_type>;\n"
		"using form = element::form;\n"
		"inline lit_t N(std::size_t n) {\n"
		"	return lit_t(n, &" << p << "_data::nts());\n"
		"}\n"
		"inline element S(lit_t sym, bool label = false) {\n"
		"	return { .f = form::symbol, .label = label, .sym = sym };\n"
		"}\n"
		"inline element X(std::initializer_list<lit_t> text) {\n"
		"	element e{ .f = form::terminal };\n"
		"	e.text.assign(text.begin(), text.end());\n"
		"	return e;\n"
		"}\n"
		"inline element P(form f, std::uint8_t min,\n"
		"	std::vector<alternative> alts)\n"
		"{\n"
		"	return { .f = f, .min = min, .alts = std::move(alts) };\n"
		"}\n"
		"inline alternative A(std::vector<element> elements,\n"
		"	bool conjunction = false, std::string guard = {})\n"
		"{\n"
		"	return { .elements = std::move(elements),\n"
		"		.conjunction = conjunction, .guard = std::move(guard) };\n"
		"}\n"
		"\n"
		<< fns <<
		"} // namespace support_\n"
		"\n"
		"// the descriptions that a TGF load with describe-rules gives\n"
		"inline descriptions_type make_descriptions() {\n"
		"	descriptions_type d;\n"
		<< calls <<
		"	return d;\n"
		"}\n"
		"\n"
		"namespace support_ {\n"
		"// the printer has its own grammar, because a parse writes into a "
			"grammar\n"
		"struct state {\n"
		"	descriptions_type descs = make_descriptions();\n"
		"	std::shared_ptr<::idni::grammar<char_type, terminal_type>> g =\n"
		"		" << p << "_data::make_grammar();\n"
		"	::idni::diagnostics::result<printer_type> printer =\n"
		"		printer_type::make(*g, &descs);\n"
		"};\n"
		"} // namespace support_\n"
		"\n"
		"// the printer of the grammar with its own guards, made once\n"
		"inline const ::idni::diagnostics::result<printer_type>& printer() {\n"
		"	static const support_::state s;\n"
		"	return s.printer;\n"
		"}\n"
		"\n"
		"inline ::idni::diagnostics::result<std::string> print(tref t) {\n"
		"	const auto& pr = printer();\n"
		"	if (pr.has_value()) return pr.value().print(t);\n"
		"	::idni::diagnostics::result<std::string> r;\n"
		"	r.report().append(pr.report());\n"
		"	return r;\n"
		"}\n"
		"\n"
		"} // namespace " << p << "_printer\n";
	if (opt.ns.size()) os << "\n} // " << opt.ns << " namespace\n";
	os <<	"#endif // __" << guard << "_PRINTER_H__\n";
	return os.str();
}

/// Write the parser of @p g. The value lists the files it wrote. A file
/// that does not open or write is an error, and no later file is written.
template <typename C = char, typename T = C>
idni::diagnostics::result<std::vector<std::string>> generate_parser_cpp(
	const std::string& tgf_filename, const grammar<C, T>& g,
	parser_gen_options opt = {})
{
	using idni::parser_strings::label;
	using idni::parser_strings::messages;
	idni::diagnostics::result<std::vector<std::string>> r;
	if (g.size() == 0) return r.with_value(std::vector<std::string>{});
	if (opt.builders && !g.descriptions())
		return r.with_error(idni::diagnostics::code::invalid_argument,
			messages::builders_need_rule_descriptions);
	if (opt.ast && !g.descriptions())
		return r.with_error(idni::diagnostics::code::invalid_argument,
			messages::ast_need_rule_descriptions);
	if (opt.printer && !g.descriptions())
		return r.with_error(idni::diagnostics::code::invalid_argument,
			messages::printer_need_rule_descriptions);
	auto file_error = [&r](std::string_view msg, const std::string& path)
		-> idni::diagnostics::result<std::vector<std::string>>
	{
		return r.with_error(idni::diagnostics::code::io_error, msg,
			{{ label::path, path }});
	};

	auto strip_pwd = [](const std::string& p) {
		auto pwd = std::filesystem::current_path().string();
		if (pwd.back() != '/') pwd += '/';
		if (p.compare(0, pwd.size(), pwd) == 0)
			return p.substr(pwd.size());
		return p;
	};
	auto strip_path = [](const std::string& p) {
		return fs::to_utf8(
			std::filesystem::path(fs::to_path(p)).filename().native());
	};
	auto strip_filename = [](const std::string& p) {
		return fs::to_utf8(
			std::filesystem::path(fs::to_path(p)).parent_path().native());
	};
	auto strip_ext = [](const std::string& p) {
		auto pos = p.rfind('.');
		return (pos == std::string::npos) ? p : p.substr(0, pos);
	};

	std::string tgf_filename_stripped = strip_pwd(tgf_filename);
	std::string basename = strip_ext(strip_path(tgf_filename_stripped));
	if (opt.name.size() == 0) opt.name = basename + "_parser";
	if (opt.output_dir.size() == 0) opt.output_dir = strip_filename(tgf_filename);
	// "C:" of Windows has no file name: it is the current folder of that
	// drive, and a separator after it would make it the root
	std::filesystem::path output_folder(fs::to_path(opt.output_dir));
	if (output_folder.has_filename()) output_folder /= "";
	if (opt.output.size() == 0) opt.output = opt.name + ".generated.h";
	if (opt.utf8) {
		opt.char_type = "char";
		opt.terminal_type = "char32_t";
		if (opt.decoder.empty()) opt.decoder = "idni::utf8_to_u32_conv";
		if (opt.encoder.empty()) opt.encoder = "idni::u32_to_utf8_conv";
	}

	const auto output_path = [&output_folder](const std::string& p) {
		return fs::to_utf8(fs::beside(output_folder.native(),
			fs::to_path(p)));
	};
	// a std::string name would be read in the system code page on Windows,
	// and the binary mode gives the same LF line ends on each system
	const auto open_output = [](const std::string& p) {
		return std::ofstream(std::filesystem::path(fs::to_path(p)),
			std::ios::binary);
	};
	const std::string header = output_path(opt.output);

	// convert name to upper case and append __PARSER_GEN_H__ as a guard at the begining
	std::string guard = opt.name;
	std::transform(guard.begin(), guard.end(), guard.begin(), ::toupper);

	std::string U = opt.terminal_type == "char32_t" ? "U" : "";
	// the terminal type, so a char32_t terminal is not cut to one char
	std::vector<T> ts{ (T)0 };
	grammar_inspector<C, T> gi(g);

	auto gen_ts = [&ts, &U]() {
		std::stringstream os;
		os << "\t";
		size_t n = 0;
		for (const T ch : ts) {
			if (++n == 10) n = 0, os << "\n\t";
			os << cpp_char_constant(ch, U) << ", ";
		}
		os << "\n";
		return os.str();
	};
	// Only the enumerator takes the new name. The name tables keep the
	// text name, so the parse trees do not change.
	std::vector<std::string> enum_names{ "nul" };
	{
		auto& x = gi.nts();
		// the generated header names these without a qualifier, so an
		// enumerator of the same name does not compile
		const std::set<std::string> generator_names{ "char_type",
			"nonterminal", "nul", "size_t", "symbol_type",
			"terminal_type", opt.name + "_nonterminals" };
		auto generator_name = [&generator_names](const std::string& s) {
			return generator_names.contains(s);
		};
		std::set<std::string> used(generator_names);
		for (size_t n = 1; n < x.size(); ++n)
			used.insert(to_std_string(x[n]));
		for (size_t n = 1; n < x.size(); ++n) {
			const std::string text = to_std_string(x[n]);
			std::string s = text;
			const bool keyword = is_cpp_keyword(s);
			if (!keyword && !generator_name(s)) {
				if (s.find("::") == std::string::npos) {
					enum_names.push_back(s);
					continue;
				}
				// x::word of a used file is the enumerator x__word
				std::string id = s;
				for (size_t i; (i = id.find("::")) != std::string::npos;)
					id.replace(i, 2, "__");
				if (used.insert(id).second) {
					enum_names.push_back(id);
					continue;
				}
				s = id;
			}
			std::string e = s + "_";
			for (size_t k = 2; used.contains(e); ++k)
				e = s + "_" + std::to_string(k);
			used.insert(e);
			r.warning(keyword ? messages::nonterminal_cpp_keyword
				: text != s ? messages::nonterminal_prefix_id_taken
				: messages::nonterminal_generator_name,
				{{ label::name, text }, { label::generated_name, e }});
			enum_names.push_back(e);
		}
	}
	auto gen_nts_enum_cte = [&enum_names]() {
		std::stringstream os;
		for (size_t n = 0; n != enum_names.size(); ++n)
			os << (n % 10 == 0 ? "\n\t\t" : "") << enum_names[n]
				<< ", ";
		os << "\n";
		return os.str();
	};
	auto gen_nts = [&gi]() {
		std::stringstream os;
		auto& x = gi.nts();
		for (size_t n = 0; n != x.size(); ++n)
			os << (n % 10 == 0 ? "\n\t" : "") <<
				"\"" << cpp_string_body(to_std_string(x[n]))
				<< "\", ";
		os << "\n";
		return os.str();
	};
	// the names, and the renames only when the grammar has one, so a
	// grammar without renames keeps the two-argument call
	auto gen_cc_fns = [&gi]() {
		std::stringstream os, renames;
		auto& x = gi.nts();
		const auto& renamed = gi.cc_fns().renamed;
		for (const auto& fn : gi.cc_fns().fns) {
			// the grammar makes these classes from its productions,
			// and the range classes come from cc.range()
			if (gi.cc_fns().is_derived(fn.first)
				|| gi.cc_fns().is_lookahead_fn(fn.first)
				|| gi.cc_fns().is_range(fn.first)) continue;
			if (!x[fn.first].size()) continue;
			auto it = renamed.find(fn.first);
			const std::string name =
				cpp_string_body(to_std_string(x[fn.first]));
			if (it == renamed.end()) os << "\t\t\"" << name << "\",\n";
			else renames << "\t\t{ \"" << cpp_string_body(it->second)
				<< "\", \"" << name << "\" },\n";
		}
		if (!renames.str().empty())
			os << "\t}, {\n" << renames.str();
		return os.str();
	};
	// the bounds of each range, after the predefined classes
	auto gen_cc_ranges = [&gi]() {
		std::stringstream os;
		for (const auto& [nt, b] : gi.cc_fns().ranges)
			os << "\tcc.range(" << nt << ", "
				<< "static_cast<terminal_type>(0x" << std::hex
				<< static_cast<uint32_t>(detail::code_point_of(b.first))
				<< "), static_cast<terminal_type>(0x"
				<< static_cast<uint32_t>(detail::code_point_of(b.second))
				<< std::dec << "));\n";
		return os.str();
	};
	auto gen_grammar_opts = [&g]() {
		std::stringstream os;
		std::array<const char*, 2> pbool = { "false", "true" };
		auto plist = [](std::ostream& os,
			const std::set<size_t>& list) -> std::ostream&
		{
			size_t i = 0;
			for (const auto& s : list) os << (i ? "," : "")
				<< (i % 10 == 0 ? "\n\t\t\t" : " ") << s, i++;
			return os;
		};
		auto pvlist = [](std::ostream& os,
			const std::set<std::vector<size_t>>& vlist)
				-> std::ostream&
		{
			size_t i = 0;
			for (const auto& v : vlist) {
				os << (i++ ? "," : "") << "\n\t\t\t{ ";
				size_t j = 0;
				for (const auto& s : v)
					os << (j++ ? ", " : "") << s;
				os << " }";
			}
			return os;
		};
		os << "\t.auto_disambiguate = "
			<< pbool[g.opt().auto_disambiguate] << ",\n";
		if (g.opt().nodisambig_list.size()) {
			os << "\t.nodisambig_list = {";
			plist(os, g.opt().nodisambig_list) << "\n\t},\n";
		}
		os << "\t.shaping = {\n";
		if (g.opt().shaping.to_trim.size()) {
			os << "\t\t.to_trim = {";
			plist(os, g.opt().shaping.to_trim) << "\n\t\t},\n";
		}
		if (g.opt().shaping.to_trim_children.size()) {
			os << "\t\t.to_trim_children = {";
			plist(os, g.opt().shaping.to_trim_children)<<"\n\t\t},\n";
		}
		if (g.opt().shaping.to_trim_children_terminals.size()) {
			os << "\t\t.to_trim_children_terminals = {";
			plist(os, g.opt().shaping.to_trim_children_terminals)
								<< "\n\t\t},\n";
		}
		os << "\t\t.trim_terminals = "
			<< pbool[g.opt().shaping.trim_terminals] << ",\n";
		if (g.opt().shaping.dont_trim_terminals_of.size()) {
			os << "\t\t.dont_trim_terminals_of = {";
			plist(os, g.opt().shaping.dont_trim_terminals_of)
				<< "\n\t\t},\n";
		}
		if (g.opt().shaping.to_inline.size()) {
			os << "\t\t.to_inline = {";
			pvlist(os, g.opt().shaping.to_inline) << "\n\t\t},\n";
		}
		os << "\t\t.inline_char_classes = "
			<< pbool[g.opt().shaping.inline_char_classes] << "\n";
		os << "\t}";
		if (g.opt().enabled_guards.size()) {
			os << ",\n\t.enabled_guards = {";
			size_t i = 0;
			for (const auto& s : g.opt().enabled_guards) os << (i ? "," : "")
				<< (i % 10 == 0 ? "\n\t\t" : " ")
				<< "\"" << cpp_string_body(s) << "\"", i++;
			os << "\n\t}";
		}
		if (g.opt().dynamic.size()) {
			os << ",\n\t.dynamic = {";
			size_t i = 0;
			for (const auto& [name, values] : g.opt().dynamic) {
				os << (i++ ? "," : "") << "\n\t\t{ \""
					<< cpp_string_body(to_std_string(name))
					<< "\", ";
				if (values.empty()) os << "{}";
				else {
					os << "{ ";
					size_t j = 0;
					for (const auto& v : values)
						os << (j++ ? ", " : "")
							<< "\""
							<< cpp_string_body(
								to_std_string(v))
							<< "\"";
					os << " }";
				}
				os << " }";
			}
			os << "\n\t}";
		}
		auto quoted = [](const std::string& v) {
			return "\"" + cpp_string_body(v) + "\"";
		};
		// a specialized binary highlights with the types of its grammar
		if (g.opt().highlights.size()) {
			os << ",\n\t.highlights = {";
			size_t i = 0;
			for (const auto& [type, names] : g.opt().highlights) {
				os << (i++ ? "," : "") << "\n\t\t{ "
					<< quoted(type) << ", { ";
				size_t j = 0;
				for (const auto& name : names)
					os << (j++ ? ", " : "") << quoted(name);
				os << " } }";
			}
			os << "\n\t}";
		}
		if (g.opt().highlight_heuristics)
			os << ",\n\t.highlight_heuristics = true";
		// a host selects a profile by name, so the profiles go with the guards
		if (g.opt().variants.size()) {
			os << ",\n\t.variants = {";
			size_t i = 0;
			for (const auto& [name, guards] : g.opt().variants) {
				os << (i++ ? "," : "") << "\n\t\t{ "
					<< quoted(name) << ", { ";
				size_t j = 0;
				for (const auto& guard : guards)
					os << (j++ ? ", " : "") << quoted(guard);
				os << " } }";
			}
			os << "\n\t}";
		}
		if (g.opt().variant.size())
			os << ",\n\t.variant = " << quoted(g.opt().variant);
		os << "\n";
		return os.str();
	};
	auto gen_opts = [&opt]() {
		std::stringstream os;
		if (opt.decoder.size()) os << "\to.codec.decode = "
			<< opt.decoder << ";\n";
		if (opt.encoder.size()) os << "\to.codec.encode = "
			<< opt.encoder << ";\n";
		return os.str();
	};
	// one pass writes the header-only form and the cells of the table source
	std::stringstream cs;
	size_t cell_count = 0;
	bool uses_ts = false;
	auto gen_prods = [&g, &gi, &ts, &cs, &cell_count, &uses_ts]() {
		std::stringstream os;
		// Runtime class matches and DFA leaves are not source alternatives.
		std::set<size_t> cc_prods = gi.cc_char_prod_ids();
		for (const auto& ps_nt : gi.cc_fns().ps)
			for (const auto& ps_ch : ps_nt.second)
				cc_prods.insert(ps_ch.second);
		auto terminal = [&ts](const lit<C, T>& l) {
			for (size_t n = 0; n != ts.size(); ++n)
				if (ts[n] == l.t()) return n;
			ts.push_back(l.t());
			return ts.size() - 1;
		};
		for (size_t i = 0; i != gi.G().size(); ++i) {
			// the generated grammar makes the prefix rules again at its load
			if (cc_prods.count(i) || gi.regular_leaf_prod_ids().count(i)
				|| gi.prefix_rule_prod_ids().count(i))
				continue;
			const auto& p = gi.G()[i];
			std::stringstream comment;
			g.print_production(comment, i, true, { false }, true);
			const std::string comment_line =
				"//" + ascii_comment(comment.str()) + "\n";
			os << comment_line;
			cs << comment_line;
			const auto guard = gi.grdm().find(i);
			cs << '\t' << p.first.n() << ", " << (guard == gi.grdm().end()
				? 0 : guard->second + 1) << ", " << p.second.size();
			cell_count += 3;
			os << "\tp(NT(" << p.first.n() << "), ";
			for (size_t k = 0; k != p.second.size(); ++k) {
				const auto& c = g.source_conjunct(i, k);
				if (k != 0) os << " & ";
				if (c.neg) os << '~';
				static constexpr const char* look[] = { "",
					"idni::ahead", "idni::not_ahead",
					"idni::behind", "idni::not_behind" };
				const char* fn = look[static_cast<size_t>(c.la)];
				os << fn << (*fn ? "(" : "") << '(';
				cs << ",  " << ((static_cast<size_t>(c.la) << 1)
					| static_cast<size_t>(c.neg)) << ", " << c.size();
				cell_count += 2 + c.size();
				bool first_l = true;
				for (const auto& l : c) {
					if (!first_l) os << "+";
					else first_l = false;
					size_t cell;
					if (l.nt()) os << "NT(" << l.n() << ")",
						cell = (l.n() << prod_table_kind_bits)
							| prod_table_nonterminal;
					else if (l.is_null()) os << "nul",
						cell = prod_table_null;
					else {
						const size_t n = terminal(l);
						os << "T(" << n << ")";
						cell = (n << prod_table_kind_bits)
							| prod_table_terminal;
						uses_ts = true;
					}
					cs << ", " << cell;
				}
				os << ')' << (*fn ? ")" : "");
			}
			os << ");\n";
			cs << ",\n";
			if (guard != gi.grdm().end())
				os << "\tp.back().guard = \""
					<< cpp_string_body(gi.guards()[guard->second])
					<< "\";\n";
		}
		return os.str();
	};
	const auto ps = gen_prods();
	// a fault of an @api override fails the generation before a file opens
	std::string ast_text;
	if (opt.ast) {
		ast_text = ast_header(g, gi, opt.name, opt.ns, opt.output,
			enum_names, tgf_filename_stripped, guard, r.report());
		if (r.has_error()) return r;
	}
	std::ofstream os = open_output(header);
	if (!os) return file_error(messages::cannot_open_file, header);
	os <<	"// This file is generated from a file " <<
					ascii_comment(tgf_filename_stripped) << " by\n"
		"//       https://github.com/IDNI/parser/src/tgf\n"
		"//\n"
		"#ifndef __" << guard << "_H__\n"
		"#define __" << guard << "_H__\n"
		"\n"
		"#include \"parser.h\"\n";
	if ((opt.decoder.size() && opt.decoder.starts_with("idni::")) ||
		(opt.encoder.size() && opt.encoder.starts_with("idni::")))
			os << "#include \"recoders.h\"\n";
	if (opt.treemr) os << "#include \"format/treemr/treemr.h\"\n";
	os <<	"\n";
	if (opt.ns.size()) os << "namespace " << opt.ns << " {\n\n";
	os << "namespace " << opt.name << "_data {\n\n";
	size_t nt_bits = static_cast<size_t>(std::ceil(std::log2(gi.nts().size())));
	os <<
		"using char_type     = " << opt.char_type << ";\n"
		"using terminal_type = " << opt.terminal_type << ";\n"
		"\n"
		"inline static constexpr size_t nt_bits = " << nt_bits << ";\n"
		"\n"
		// function-local statics: a program that never calls one of these
		// accessors links no initializer for its table
		"inline const std::vector<std::string>& symbol_names() {\n"
		"	static const std::vector<std::string> v{"
			<< gen_nts() <<
		"};\n"
		"	return v;\n"
		"}\n"
		"\n"
		"inline ::idni::nonterminals<char_type, terminal_type>& nts() {\n"
		"	static ::idni::nonterminals<char_type, terminal_type> v{\n"
		"		symbol_names() };\n"
		"	return v;\n"
		"}\n"
		"\n"
		"inline std::vector<terminal_type>& terminals() {\n"
		"	static std::vector<terminal_type> v{\n"
			<< gen_ts() <<
		"};\n"
		"	return v;\n"
		"}\n"
		"\n"
		"inline ::idni::char_class_fns<terminal_type>& char_classes() {\n";
	if (const std::string ranges = gen_cc_ranges(); ranges.empty()) os <<
		"	static ::idni::char_class_fns<terminal_type> v =\n"
		"	::idni::predefined_char_classes<char_type, terminal_type>({\n"
			<< gen_cc_fns() <<
		"	}, nts());\n";
	else os <<
		"	static ::idni::char_class_fns<terminal_type> v = [] {\n"
		"	auto cc = ::idni::predefined_char_classes<char_type,\n"
		"		terminal_type>({\n"
			<< gen_cc_fns() <<
		"	}, nts());\n"
			<< ranges <<
		"	return cc;\n"
		"	}();\n";
	os <<
		"	return v;\n"
		"}\n"
		"\n"
		"// cl leaves the guard of a static in progress when its aggregate init throws\n"
		"#if defined(_MSC_VER) && !defined(__clang__)\n"
		"__declspec(noinline)\n"
		"#endif\n"
		"inline ::idni::grammar<char_type, terminal_type>::options\n"
		"	make_grammar_options()\n"
		"{\n"
		"	return {\n"
		"	.transform_negation = false,\n"
			<< gen_grammar_opts() <<
		"};\n"
		"}\n"
		"\n"
		"inline ::idni::grammar<char_type, terminal_type>::options&\n"
		"	grammar_options()\n"
		"{\n"
		"	static ::idni::grammar<char_type, terminal_type>::options v =\n"
		"		make_grammar_options();\n"
		"	return v;\n"
		"}\n"
		"\n"
		"inline auto make_parser_options() {\n"
		"\tauto o = ::idni::default_parser_options"
			"<char_type, terminal_type>();\n"
			<< gen_opts() <<
		"\treturn o;\n"
		"}\n"
		"\n"
		"inline ::idni::prods<char_type, terminal_type>& start_symbol() {\n"
		"	static ::idni::prods<char_type, terminal_type> v{ nts()("
						<< gi.start().n() << ") };\n"
		"	return v;\n"
		"}\n"
		"\n";

	// grammar table; inline in the header it lands in every including TU
	// a function-local static, so two threads never fill the table twice
	const std::string productions_body =
		"	static idni::prods<char_type, terminal_type> p = [] {\n"
		"	idni::prods<char_type, terminal_type>\n"
		"		p, nul(idni::lit<char_type, terminal_type>{});\n"
		// one accessor call each, not one per literal. A grammar with no
		// terminal literal reads no terminal.
		+ std::string(uses_ts ? "	const auto& ts = terminals();\n" : "") +
		"	auto& ns = nts();\n"
		"	#define  T(x) (idni::prods<char_type, terminal_type>{ ts[x] })\n"
		"	#define NT(x) (idni::prods<char_type, terminal_type>{ ns(x) })\n"
		+ ps +
		"	#undef T\n"
		"	#undef NT\n"
		"	return p;\n"
		"	}();\n"
		"	return p;\n";

	if (opt.header_only) os <<
		"inline idni::prods<char_type, terminal_type>& productions() {\n"
			<< productions_body <<
		"}\n";
	else os <<
		"#ifdef TAU_PARSER_BUILD_HEADER_ONLY\n"
		"inline idni::prods<char_type, terminal_type>& productions() {\n"
			<< productions_body <<
		"}\n"
		"#else\n"
		// a table object with no parser function gives the linker no slow copy
		"const ::idni::prod_table& productions_table();\n"
		"\n"
		"inline idni::prods<char_type, terminal_type>& productions() {\n"
		"	static idni::prods<char_type, terminal_type> p =\n"
		"		::idni::prods_from_table<char_type, terminal_type>(\n"
		"			productions_table(), terminals(), nts());\n"
		"	return p;\n"
		"}\n"
		"#endif\n";

	os <<	"\n"
		"inline ::idni::grammar<char_type, terminal_type>& grammar() {\n"
		"	static ::idni::grammar<char_type, terminal_type> v(nts(),\n"
		"		productions(), start_symbol(), char_classes(),\n"
		"		grammar_options());\n"
		"	return v;\n"
		"}\n"
		"\n"
		// a parse writes the char-class productions into its grammar
		"inline std::shared_ptr<::idni::grammar<char_type, terminal_type>>\n"
		"	make_grammar()\n"
		"{\n"
		"	return std::make_shared<::idni::grammar<char_type,\n"
		"		terminal_type>>(nts(), productions(), start_symbol(),\n"
		"		char_classes(), grammar_options());\n"
		"}\n"
		"\n"
		// one analysis for all threads: a thread only reads the prototype
		"inline std::shared_ptr<::idni::grammar<char_type, terminal_type>>\n"
		"	make_thread_grammar()\n"
		"{\n"
		"	static const std::shared_ptr<const ::idni::grammar<char_type,\n"
		"		terminal_type>> prototype = [] {\n"
		"		auto g = make_grammar();\n"
		"		if (g->opt().regular_scan) (void)g->regular();\n"
		"		return g;\n"
		"	}();\n"
		"	auto g = make_grammar();\n"
		"	g->adopt_regular(*prototype);\n"
		"	return g;\n"
		"}\n"
		"\n"
		"} // namespace " << opt.name << "_data\n"
		"\n"
		"struct " << opt.name << "_nonterminals {\n"
		"	enum nonterminal {"
			<< gen_nts_enum_cte() <<
		"	};\n"
		"};\n"
		"\n"
		"#ifdef _MSC_VER\n"
		"// the base parser puts its chart indexes on a cache line, so the padding is wanted\n"
		"#\tpragma warning(push)\n"
		"#\tpragma warning(disable : 4324)\n"
		"#endif\n"
		"struct " << opt.name << " : public idni::parser<"
			<< opt.char_type << ", " << opt.terminal_type << ">, "
			"public " << opt.name << "_nonterminals {\n"
		"	static " << opt.name << "& instance() {\n"
		"		static " << opt.name << " inst;\n"
		"		return inst;\n"
		"	}\n"
		"	// each thread owns its grammar, because a parse writes into it\n"
		"	static " << opt.name << "& thread_instance() {\n"
		"		[[maybe_unused]] thread_local const bool checked =\n"
		"			(assert(::idni::thread_use_ok()), true);\n"
		"		thread_local " << opt.name << " inst(\n"
		"			" << opt.name << "_data::make_thread_grammar());\n"
		"		return inst;\n"
		"	}\n"
		"	" << opt.name << "() : idni::parser<char_type, terminal_type>(\n"
		"		" << opt.name << "_data::grammar(),\n"
		"		" << opt.name << "_data::make_parser_options()) {}\n"
		"	explicit " << opt.name << "(std::shared_ptr<\n"
		"		::idni::grammar<char_type, terminal_type>> g)\n"
		"		: idni::parser<char_type, terminal_type>(std::move(g),\n"
		"		" << opt.name << "_data::make_parser_options()) {}\n"
		"	size_t id(const std::basic_string<char_type>& name) {\n"
		"		return " << opt.name << "_data::nts().get(name);\n"
		"	}\n"
		"	const std::basic_string<char_type>& name(size_t id) {\n"
		"		return " << opt.name << "_data::nts().get(id);\n"
		"	}\n"
		"	symbol_type literal(const nonterminal& nt) {\n"
		"		return symbol_type(nt, &" << opt.name << "_data::nts());\n"
		"	}\n";
	if (opt.treemr) os <<
		"	auto matcher(std::string_view pattern) const {\n"
		"		return ::idni::treemr::matcher_for(*this, pattern);\n"
		"	}\n";
	os <<	"};\n"
		"#ifdef _MSC_VER\n"
		"#\tpragma warning(pop)\n"
		"#endif\n"
		"\n";
	if (opt.ns.size()) os << "\n} // " <<opt.ns<< " namespace\n";
	os <<	"#endif // __" << guard << "_H__\n";
	// a full disk or a lost device shows only when the buffer goes out
	os.close();
	if (!os) return file_error(messages::cannot_write_file, header);

	std::vector<std::string> files{ header };
	if (opt.builders) {
		const std::string path = output_path(opt.name
			+ "_builders.generated.h");
		std::ofstream bs = open_output(path);
		if (!bs) return file_error(messages::cannot_open_file, path);
		bs << builders_header(g, gi, opt, enum_names, U,
			tgf_filename_stripped, guard, r.report());
		bs.close();
		if (!bs) return file_error(messages::cannot_write_file, path);
		files.push_back(path);
	}
	if (opt.ast) {
		const std::string path = output_path(opt.name
			+ "_ast.generated.h");
		std::ofstream as = open_output(path);
		if (!as) return file_error(messages::cannot_open_file, path);
		as << ast_text;
		as.close();
		if (!as) return file_error(messages::cannot_write_file, path);
		files.push_back(path);
	}
	if (opt.printer) {
		const std::string path = output_path(opt.name
			+ "_printer.generated.h");
		std::ofstream ps = open_output(path);
		if (!ps) return file_error(messages::cannot_open_file, path);
		ps << printer_header(g, opt, enum_names, U,
			tgf_filename_stripped, guard);
		ps.close();
		if (!ps) return file_error(messages::cannot_write_file, path);
		files.push_back(path);
	}
	if (opt.header_only) return r.with_value(std::move(files));

	// companion translation unit holding the grammar table, compiled once
	const std::string cpp_name = opt.name + ".generated.cpp";
	const std::string source = output_path(cpp_name);
	std::ofstream ss = open_output(source);
	if (!ss) return file_error(messages::cannot_open_file, source);
	ss <<	"// This file is generated from a file " <<
					ascii_comment(tgf_filename_stripped) << " by\n"
		"//       https://github.com/IDNI/parser/src/tgf\n"
		"//\n"
		"// The grammar table is data here, so it is compiled once, not "
			"per TU.\n"
		"//\n"
		"#include \"prod_table.h\"\n"
		"\n";
	if (opt.ns.size()) ss << "namespace " << opt.ns << " {\n\n";
	ss <<	"namespace " << opt.name << "_data {\n"
		"\n"
		"#ifndef TAU_PARSER_BUILD_HEADER_ONLY\n"
		"namespace {\n"
		"\n"
		"const std::uint32_t cells[] = {\n"
			// an array needs one element, the size says that it is unused
			<< (cell_count ? cs.str() : "\t0\n") <<
		"};\n"
		"\n";
	if (gi.guards().empty()) ss <<
		"constexpr ::idni::prod_table table{ cells, " << cell_count
			<< ", nullptr, 0 };\n";
	else {
		ss << "const char* const guards[] = {";
		for (size_t n = 0; n != gi.guards().size(); ++n)
			ss << (n ? "," : "") << (n % 8 == 0 ? "\n\t" : " ")
				<< "\"" << cpp_string_body(gi.guards()[n])
				<< "\"";
		ss << "\n};\n"
		"\n"
		"constexpr ::idni::prod_table table{ cells, " << cell_count
			<< ",\n\tguards, " << gi.guards().size() << " };\n";
	}
	ss <<	"\n"
		"} // namespace\n"
		"\n"
		"const ::idni::prod_table& productions_table();\n"
		"const ::idni::prod_table& productions_table() { return table; }\n"
		"#endif\n"
		"\n"
		"} // namespace " << opt.name << "_data\n";
	if (opt.ns.size()) ss << "\n} // " << opt.ns << " namespace\n";
	ss.close();
	if (!ss) return file_error(messages::cannot_write_file, source);
	files.push_back(source);
	return r.with_value(std::move(files));
}

/// The option describe-rules is true while it lives, and gets its old value
/// back at its end. A repository that lacks the option gets a scope of its
/// own with the grammar options.
struct describe_rules_scope {
	std::optional<idni::options_repository> own;
	std::optional<idni::options_scope> scope;
	bool old = false, restore = false;
	explicit describe_rules_scope(bool on) {
		if (!on) return;
		auto& repo = idni::options();
		if (repo.find("describe-rules")) {
			old = repo.get<bool>("describe-rules");
			repo.set("describe-rules", true);
			restore = true;
			return;
		}
		own.emplace();
		if (own->declare(grammar_option_set()).has_error()) return;
		own->set("describe-rules", true);
		scope.emplace(*own);
	}
	~describe_rules_scope() {
		if (restore) idni::options().set("describe-rules", old);
	}
	describe_rules_scope(const describe_rules_scope&) = delete;
	describe_rules_scope& operator=(const describe_rules_scope&) = delete;
};

// generate_parser_cpp_from_* returns a result<vector<string>> whose report
// holds the report of the load and of the generator. On success the value
// lists the files it wrote. On failure the value is absent and the report
// carries the errors. Caller prints the report once at the end via
// print_and_ok().
// @p sources holds the texts of the used files by their logical names, so
// the generation reads no file.
template <typename C = char, typename T = C>
idni::diagnostics::result<std::vector<std::string>>
generate_parser_cpp_from_string(
	const std::string& tgf_filename,
	const std::basic_string<C>& grammar_tgf,
	typename tgf<C, T>::source_map sources,
	parser_gen_options opt = {},
	bool measure = false)
{
	nonterminals<C, T> nts;
	auto gr = [&] {
		describe_rules_scope describe(opt.builders || opt.ast
			|| opt.printer);
		return tgf<C, T>::from_string(nts, grammar_tgf, std::move(sources),
			measure);
	}();
	idni::diagnostics::result<std::vector<std::string>> r;
	auto g = r.merge_take(std::move(gr));
	if (!g) return r;
	auto files = r.merge_take(generate_parser_cpp(tgf_filename, *g, opt));
	if (files) r.emplace(std::move(*files));
	return r;
}

template <typename C = char, typename T = C>
idni::diagnostics::result<std::vector<std::string>>
generate_parser_cpp_from_string(
	const std::string& tgf_filename,
	const std::basic_string<C>& grammar_tgf,
	parser_gen_options opt = {},
	bool measure = false)
{
	return generate_parser_cpp_from_string<C, T>(tgf_filename, grammar_tgf,
		{}, std::move(opt), measure);
}

template <typename C = char, typename T = C>
idni::diagnostics::result<std::vector<std::string>>
generate_parser_cpp_from_file(
	const std::string& tgf_filename,
	parser_gen_options opt = {},
	bool measure = false)
{
	nonterminals<C, T> nts;
	auto gr = [&] {
		describe_rules_scope describe(opt.builders || opt.ast
			|| opt.printer);
		return tgf<C, T>::from_file(nts, tgf_filename, measure);
	}();
	idni::diagnostics::result<std::vector<std::string>> r;
	auto g = r.merge_take(std::move(gr));
	if (!g) return r;
	auto files = r.merge_take(generate_parser_cpp(tgf_filename, *g, opt));
	if (files) r.emplace(std::move(*files));
	return r;
}

} // idni namespace
#endif //__IDNI__PARSER__TGF__PARSER_GEN_H__
