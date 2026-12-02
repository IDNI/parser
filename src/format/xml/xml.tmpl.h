// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FORMAT__XML_TMPL_H__
#define __IDNI__PARSER__FORMAT__XML_TMPL_H__

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "xml.h"

namespace idni::format::xml {

namespace detail {

inline size_t count_code_points(std::string_view s) {
	size_t cp = 0;
	for (const char c : s)
		if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++cp;
	return cp;
}

inline size_t source_map::code_point_at(size_t byte) const {
	return count_code_points(text.substr(0, std::min(byte, text.size())));
}

inline size_t source_map::input_code_point(size_t cp) const {
	return cp + static_cast<size_t>(std::upper_bound(joined_cp.begin(),
		joined_cp.end(), cp) - joined_cp.begin());
}

inline size_t source_map::input_byte(size_t byte) const {
	return byte + static_cast<size_t>(std::upper_bound(joined_byte.begin(),
		joined_byte.end(), byte) - joined_byte.begin());
}

// A line ends at LF, at CR LF and at a lone CR (section 2.11 of XML 1.0).
inline std::array<diagnostics::attr_in, 3> source_map::pos(size_t cp) const {
	size_t line = 1, col = 1, k = 0;
	for (size_t i = 0; i < text.size() && k < cp; ++i) {
		const char c = text[i];
		if ((static_cast<unsigned char>(c) & 0xC0) == 0x80) continue;
		++k;
		if (c == '\n' || (c == '\r'
				&& (i + 1 == text.size() || text[i + 1] != '\n'))) {
			++line;
			col = 1;
		} else ++col;
	}
	return { diagnostics::attr_in{ label::loc, input_code_point(cp) },
		diagnostics::attr_in{ label::line, line },
		diagnostics::attr_in{ label::col, col } };
}

// The parser then sees LF only, so its lines and columns are the lines and
// columns of the input. Each CR LF becomes LF and each lone CR becomes LF.
inline std::string normalize_line_ends(std::string_view in, source_map& m) {
	std::string out;
	out.reserve(in.size());
	size_t cp = 0;
	for (size_t i = 0; i < in.size(); ++i) {
		const char c = in[i];
		if (c == '\r' && i + 1 < in.size() && in[i + 1] == '\n') {
			m.joined_cp.push_back(cp);
			m.joined_byte.push_back(out.size());
			continue;
		}
		if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++cp;
		out += c == '\r' ? '\n' : c;
	}
	return out;
}

inline void xml_report_parse_error(diagnostics::report& rep,
	xml_parser::error err, const source_map& m)
{
	if (err.ctxt.empty()) return;
	if (err.loc != SIZE_MAX) err.loc = m.input_code_point(err.loc);
	if (err.invalid_input) err.input_pos = m.input_byte(err.input_pos);
	const auto msg = err.to_str(xml_parser::error::INFO_DETAILED);
	if (err.invalid_input)
		rep.error(code::invalid_utf8, msg,
			{ { label::loc, err.loc }, { label::line, err.line },
				{ label::col, err.col }, { label::byte, err.input_pos } });
	else
		rep.error(code::parse_error, msg,
			{ { label::loc, err.loc }, { label::line, err.line },
				{ label::col, err.col } });
}

inline size_t skip_past(std::string_view text, size_t i,
	std::string_view close)
{
	const size_t at = text.find(close, i);
	return at == std::string_view::npos ? text.size() : at + close.size();
}

// A '>' in a quoted value or in an internal subset does not end the markup.
inline size_t skip_markup(std::string_view text, size_t i) {
	size_t brackets = 0;
	while (i < text.size()) {
		const char c = text[i];
		if (c == '"' || c == '\'') {
			i = skip_past(text, i + 1, std::string_view(&text[i], 1));
			continue;
		}
		if (brackets > 0 && text.substr(i, 4) == "<!--") {
			i = skip_past(text, i + 4, "-->");
			continue;
		}
		if (brackets > 0 && text.substr(i, 2) == "<?") {
			i = skip_past(text, i + 2, "?>");
			continue;
		}
		++i;
		if (c == '[') ++brackets;
		else if (c == ']' && brackets > 0) --brackets;
		else if (c == '>' && brackets == 0) break;
	}
	return i;
}

// The position of the first start tag deeper than @p max_depth. The scan
// runs before the parse, so a deep input stops before the parse grows.
inline std::optional<size_t> first_nesting_over_depth(
	std::string_view text, size_t max_depth)
{
	if (max_depth == 0) return std::nullopt;
	size_t depth = 0;
	for (size_t i = 0; i < text.size();) {
		if (text[i] != '<') { ++i; continue; }
		const std::string_view rest = text.substr(i);
		if (rest.starts_with("<!--")) i = skip_past(text, i + 4, "-->");
		else if (rest.starts_with("<![CDATA["))
			i = skip_past(text, i + 9, "]]>");
		else if (rest.starts_with("<?")) i = skip_past(text, i + 2, "?>");
		else if (rest.starts_with("<!")) i = skip_markup(text, i + 2);
		else if (rest.starts_with("</")) {
			if (depth > 0) --depth;
			i = skip_markup(text, i + 2);
		} else {
			if (++depth > max_depth) return i;
			const size_t end = skip_markup(text, i + 1);
			if (end >= 2 && text[end - 1] == '>' && text[end - 2] == '/')
				--depth;
			i = end;
		}
	}
	return std::nullopt;
}

inline void report_too_deep(diagnostics::result<tref>& R,
	const source_map& m, size_t byte, size_t max_depth)
{
	const auto pa = m.pos(m.code_point_at(byte));
	R.error(code::out_of_range, parser_strings::messages::xml_too_deep,
		{ { label::limit, max_depth }, pa[0], pa[1], pa[2] });
}

// The reader reads only the shaped tree, so the build makes no second tree.
// The grammar of the parser outlives the result.
inline xml_parser::parse_options read_parse_options(xml_parser& p,
	const read_options& opts)
{
	xml_parser::parse_options po;
	if (opts.max_input != 0) po.max_length = opts.max_input;
	po.report_syntax_error = false;
	po.build_shaping = &p.get_grammar().opt().shaping;
	return po;
}

} // namespace detail

inline read_options read_options::lenient(size_t max_depth,
	size_t max_entity_expansion)
{
	return { .max_depth = max_depth,
		.max_entity_expansion = max_entity_expansion };
}

// Each repository needs its own declaration: options() is per thread, and
// an options_scope makes another repository current.
inline diagnostics::result<void> ensure_xml_options_declared() {
	auto& repo = idni::options();
	if (repo.find("xml-max-depth")) return diagnostics::result<void>{};
	return repo.declare(xml_option_set());
}

// A repository value can make a limit of the caller stricter, but it never
// removes it: the smaller limit that is not 0 wins.
inline read_options merge_xml_read_options(const read_options& caller) {
	read_options o = caller;
	if (ensure_xml_options_declared().has_error()) return o;
	auto& repo = idni::options();
	auto limit = [&repo](size_t& field, std::string_view name) {
		if (!repo.given(name)) return;
		const size_t v = repo.get<size_t>(name);
		if (v != 0 && (field == 0 || v < field)) field = v;
	};
	if (repo.given("xml-keep-comments"))
		o.keep_comments = repo.get<bool>("xml-keep-comments");
	limit(o.max_depth, "xml-max-depth");
	limit(o.max_entity_expansion, "xml-max-entity-expansion");
	limit(o.max_input, "xml-max-input");
	limit(o.max_base_bytes, "xml-max-base-bytes");
	return o;
}

inline diagnostics::result<document> read(std::string_view text,
	const read_options& o)
{
	diagnostics::result<document> R;
	auto t = tree::get(text, o);
	R.append(std::move(t).report());
	if (!t.has_value()) return R;
	return std::move(R).with_value(document{ t.value() });
}

inline diagnostics::result<tref> tree::get(std::string_view text,
	const read_options& o)
{
	return diagnostics::guarded<tref>([&] {
		diagnostics::result<tref> R;
		const read_options opts = merge_xml_read_options(o);
		detail::source_map input;
		input.text = text;
		if (opts.max_input != 0 && text.size() > opts.max_input) {
			const auto pa = input.pos(input.code_point_at(opts.max_input));
			R.error(code::out_of_range,
				parser_strings::messages::xml_input_too_long,
				{ { label::limit, opts.max_input }, pa[0], pa[1], pa[2] });
			return R;
		}
		if (auto at = detail::first_nesting_over_depth(text,
				opts.max_depth); at) {
			detail::report_too_deep(R, input, *at, opts.max_depth);
			return R;
		}
		detail::source_map parsed;
		std::string normalized;
		if (text.find('\r') != std::string_view::npos) {
			normalized = detail::normalize_line_ends(text, parsed);
			parsed.text = normalized;
		} else parsed.text = text;
		auto& p = xml_parser::instance();
		auto r = p.parse(parsed.text.data(), parsed.text.size(),
			detail::read_parse_options(p, opts));
		if (!r.found) {
			if (!r.report().empty()) R.append(std::move(r.report()));
			detail::xml_report_parse_error(R.report(), r.parse_error, parsed);
			return R;
		}
		if (!r.report().empty()) R.append(std::move(r.report()));
		auto x = from_parse(parse_tree::get(r.get_shaped_tree2()), parsed,
			opts);
		const tref root = x.has_value() ? x.value() : nullptr;
		R.append(std::move(x).report());
		if (root == nullptr) return R;
		return std::move(R).with_value(root);
	}, code::internal_error, diagnostics::code_name(code::internal_error));
}

} // namespace idni::format::xml

#endif // __IDNI__PARSER__FORMAT__XML_TMPL_H__
