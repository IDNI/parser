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

namespace idni {

/// True for a C++26 keyword or alternative token, which cannot name an
/// enumerator.
inline bool is_cpp_keyword(std::string_view s) {
	// sorted, for the binary search
	static constexpr std::array<std::string_view, 93> words = {
		"alignas", "alignof", "and", "and_eq", "asm", "auto",
		"bitand", "bitor", "bool", "break", "case", "catch", "char",
		"char16_t", "char32_t", "char8_t", "class", "co_await",
		"co_return", "co_yield", "compl", "concept", "const",
		"const_cast", "consteval", "constexpr", "constinit",
		"continue", "contract_assert", "decltype", "default",
		"delete", "do", "double", "dynamic_cast", "else", "enum",
		"explicit", "export", "extern", "false", "float", "for",
		"friend", "goto", "if", "inline", "int", "long", "mutable",
		"namespace", "new", "noexcept", "not", "not_eq", "nullptr",
		"operator", "or", "or_eq", "private", "protected", "public",
		"register", "reinterpret_cast", "requires", "return",
		"short", "signed", "sizeof", "static", "static_assert",
		"static_cast", "struct", "switch", "template", "this",
		"thread_local", "throw", "true", "try", "typedef", "typeid",
		"typename", "union", "unsigned", "using", "virtual", "void",
		"volatile", "wchar_t", "while", "xor", "xor_eq"
	};
	return std::binary_search(words.begin(), words.end(), s);
}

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
		if (cp < 0x20 || cp >= 0x80) {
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
};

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
		auto pos = p.rfind('/');
		return (pos == std::string::npos) ? p : p.substr(pos + 1);
	};
	auto strip_filename = [](const std::string& p) {
		auto pos = p.rfind('/');
		return (pos == std::string::npos) ? "" : p.substr(0, pos);
	};
	auto strip_ext = [](const std::string& p) {
		auto pos = p.rfind('.');
		return (pos == std::string::npos) ? p : p.substr(0, pos);
	};

	std::string tgf_filename_stripped = strip_pwd(tgf_filename);
	std::string basename = strip_ext(strip_path(tgf_filename_stripped));
	if (opt.name.size() == 0) opt.name = basename + "_parser";
	if (opt.output_dir.size() == 0) opt.output_dir = strip_filename(tgf_filename);
	if (opt.output_dir.size() && opt.output_dir.back() != '/')
		opt.output_dir += '/';
	if (opt.output.size() == 0) opt.output = opt.name + ".generated.h";
	if (opt.utf8) {
		opt.char_type = "char";
		opt.terminal_type = "char32_t";
		if (opt.decoder.empty()) opt.decoder = "idni::utf8_to_u32_conv";
		if (opt.encoder.empty()) opt.encoder = "idni::u32_to_utf8_conv";
	}

	const std::string header = opt.output_dir + opt.output;
	std::ofstream os(header);
	if (!os) return file_error(messages::cannot_open_file, header);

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
			std::string s = to_std_string(x[n]);
			const bool keyword = is_cpp_keyword(s);
			if (!keyword && !generator_name(s)) {
				enum_names.push_back(s);
				continue;
			}
			std::string e = s + "_";
			for (size_t k = 2; used.contains(e); ++k)
				e = s + "_" + std::to_string(k);
			used.insert(e);
			r.warning(keyword ? messages::nonterminal_cpp_keyword
				: messages::nonterminal_generator_name,
				{{ label::name, s }, { label::generated_name, e }});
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
	auto gen_prods = [&g, &gi, &ts, &cs, &cell_count]() {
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
		// one accessor call each, not one per literal
		"	const auto& ts = terminals();\n"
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

	if (opt.header_only) return r.with_value(
		std::vector<std::string>{ header });

	// companion translation unit holding the grammar table, compiled once
	const std::string cpp_name = opt.name + ".generated.cpp";
	const std::string source = opt.output_dir + cpp_name;
	std::ofstream ss(source);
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
	return r.with_value(std::vector<std::string>{ header, source });
}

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
	auto gr = tgf<C, T>::from_string(nts, grammar_tgf, std::move(sources),
		measure);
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
	auto gr = tgf<C, T>::from_file(nts, tgf_filename, measure);
	idni::diagnostics::result<std::vector<std::string>> r;
	auto g = r.merge_take(std::move(gr));
	if (!g) return r;
	auto files = r.merge_take(generate_parser_cpp(tgf_filename, *g, opt));
	if (files) r.emplace(std::move(*files));
	return r;
}

} // idni namespace
#endif //__IDNI__PARSER__TGF__PARSER_GEN_H__
