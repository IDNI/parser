// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__SYNTAX_HIGHLIGHTING_TMPL_H__
#define __IDNI__PARSER__SYNTAX_HIGHLIGHTING_TMPL_H__

#include <sstream>
#include <cstring>
#include <cctype>
#include <algorithm>
#include <array>

#include "grammar_inspector.h"
#include "utility/charclasses.h"

namespace idni {

namespace detail {

// A byte for char terminals, a code point for wider terminals.
template <typename T>
uint32_t terminal_code(T t) {
	if constexpr (std::is_same_v<T, char>)
		return static_cast<unsigned char>(t);
	else return static_cast<uint32_t>(t);
}

// A code point above ASCII is a letter, so it never reads as an operator.
// A byte above ASCII keeps the C locale rules of the char grammar.
template <typename T>
bool terminal_is_word(uint32_t c) {
	if (c < 0x80) return std::isalnum(static_cast<int>(c)) || c == '_';
	return !std::is_same_v<T, char>;
}
template <typename T>
bool terminal_is_alpha(uint32_t c) {
	if (c < 0x80) return std::isalpha(static_cast<int>(c));
	return !std::is_same_v<T, char>;
}

} // namespace detail

// --- token_classifier ---

inline const std::vector<std::string>& token_legend::token_type_names() {
	static const std::vector<std::string> names(
		highlight_token_types.begin(), highlight_token_types.end());
	return names;
}

inline const std::vector<std::string>&
	token_legend::token_modifier_names()
{
	static const std::vector<std::string> names = {
		"declaration",
		"readonly",
		"defaultLibrary",
	};
	return names;
}

inline uint32_t token_legend::type_index(const std::string& name) {
	const auto& names = token_type_names();
	for (size_t i = 0; i < names.size(); ++i)
		if (names[i] == name) return static_cast<uint32_t>(i);
	return no_type;
}

// one color for each type of highlight_token_types, in its order
inline term::color token_legend::type_color(uint32_t type) {
	static constexpr std::array<term::color, 8> by_type = {
		term::MAGENTA, term::YELLOW, term::GREEN, term::DARK_GRAY,
		term::CYAN, term::BLUE, term::DEFAULT, term::LIGHT_GRAY };
	static_assert(by_type.size() == highlight_token_types.size());
	return type < by_type.size() ? by_type[type] : term::DEFAULT;
}

inline std::string colored_text(const std::string& src,
	const std::vector<highlight_token>& tokens, const term::colors& tc)
{
	std::string out;
	size_t at = 0;
	for (const auto& t : tokens) {
		if (t.start < at || t.end > src.size()) continue;
		out.append(src, at, t.start - at);
		out += tc(token_legend::type_color(t.type));
		out.append(src, t.start, t.end - t.start);
		out += tc.CLEAR();
		at = t.end;
	}
	out.append(src, at, std::string::npos);
	return out;
}

inline uint32_t token_legend::default_type() {
	// Neutral default: unclassified nonterminals map to "variable".
	return type_index("variable");
}

template <typename T>
inline uint32_t basic_token_classifier<T>::classify(size_t nt_id) const {
	auto it = nt_to_type_.find(nt_id);
	return it != nt_to_type_.end() ? it->second : no_type;
}

template <typename T>
inline bool basic_token_classifier<T>::is_char_class_nt(size_t nt_id) const {
	return char_class_nts_.count(nt_id) != 0;
}

template <typename T>
inline bool basic_token_classifier<T>::is_transparent_nt(size_t nt_id) const {
	return transparent_nts_.count(nt_id) != 0;
}

// Anchors the first and last literal segments of pat unless they border a '*'.
template <typename T>
inline bool basic_token_classifier<T>::glob_match(const std::string& pat,
	const std::string& name)
{
	if (pat.find('*') == std::string::npos) return pat == name;
	std::vector<std::string> segs;
	size_t start = 0;
	for (size_t i = 0; i <= pat.size(); ++i) {
		if (i == pat.size() || pat[i] == '*') {
			segs.push_back(pat.substr(start, i - start));
			start = i + 1;
		}
	}
	bool starts_star = pat.front() == '*';
	bool ends_star   = pat.back() == '*';
	size_t pos = 0;
	for (size_t i = 0; i < segs.size(); ++i) {
		const std::string& seg = segs[i];
		if (seg.empty()) continue;
		bool is_first = i == 0, is_last = i + 1 == segs.size();
		if (is_first && !starts_star) {
			if (name.compare(0, seg.size(), seg) != 0) return false;
			pos = seg.size();
		} else if (is_last && !ends_star) {
			if (name.size() < seg.size()
				|| name.size() - seg.size() < pos)
				return false;
			if (name.compare(name.size() - seg.size(),
				seg.size(), seg) != 0) return false;
		} else {
			size_t found = name.find(seg, pos);
			if (found == std::string::npos) return false;
			pos = found + seg.size();
		}
	}
	return true;
}

template <typename T>
inline bool basic_token_classifier<T>::produces_digit_class(
	const grammar<char, T>& g, size_t nt_id,
	std::set<size_t>& visited) const
{
	if (!visited.insert(nt_id).second) return false;
	grammar_inspector<char, T> gi(g);
	const auto& prods = gi.G();
	for (const auto& pr : prods) {
		if (!pr.first.nt() || pr.first.n() != nt_id) continue;
		for (const auto& c : pr.second) {
			if (c.neg || c.la != lookahead::none) continue;
			for (const auto& l : c) {
				if (!l.nt()) continue;
				if (digit_class_nts_.count(l.n())) return true;
				// Only descend through transparent EBNF helpers, never real rules.
				if (transparent_nts_.count(l.n())
					&& produces_digit_class(g, l.n(), visited))
					return true;
			}
		}
	}
	return false;
}

template <typename T>
inline char basic_token_classifier<T>::boundary_quote(
	const grammar<char, T>& g, const lit<char, T>& l) const
{
	if (!l.nt()) {
		if (l.is_null()) return 0;
		const uint32_t c = detail::terminal_code(l.t());
		return (c == '"' || c == '\'') ? static_cast<char>(c) : 0;
	}
	// A nonterminal is a quote boundary only if every production is a
	// single quote terminal.
	grammar_inspector<char, T> gi(g);
	const auto& prods = gi.G();
	char found = 0;
	bool any = false;
	for (const auto& pr : prods) {
		if (!pr.first.nt() || pr.first.n() != l.n()) continue;
		if (pr.second.size() != 1 || pr.second[0].neg
			|| pr.second[0].la != lookahead::none) return 0;
		const auto& seq = pr.second[0];
		if (seq.size() != 1) return 0;
		const auto& t = seq[0];
		if (t.nt() || t.is_null()) return 0;
		const char c = static_cast<char>(detail::terminal_code(t.t()));
		if (c != '"' && c != '\'') return 0;
		if (any && c != found) return 0;
		found = c;
		any = true;
	}
	return any ? found : 0;
}

// Classifies a nonterminal by its productions: quoted bodies, literal
// words or punctuation, digit classes.
template <typename T>
inline uint32_t basic_token_classifier<T>::classify_by_content(
	const grammar<char, T>& g, size_t nt_id) const
{
	grammar_inspector<char, T> gi(g);
	const auto& prods = gi.G();

	bool has_alt = false;
	bool string_wrapped = false;
	bool all_alts_literal = true;   // every alternative is a pure literal
	bool any_literal_alt = false;
	// type suggested by the first pure-literal alternative that suggests one
	uint32_t first_lit_type = no_type;

	for (const auto& pr : prods) {
		if (!pr.first.nt() || pr.first.n() != nt_id) continue;
		has_alt = true;
		const auto& body = pr.second;   // vector<lits>, one per conjunct

		// literal / quote detection on a single positive conjunct
		if (body.size() == 1 && !body[0].neg
			&& body[0].la == lookahead::none) {
			const auto& seq = body[0];
			// A quote-delimited body's boundaries may be terminals or quote-only nts.
			if (seq.size() >= 2) {
				char fc = boundary_quote(g, seq.front());
				char bc = boundary_quote(g, seq.back());
				if (fc && fc == bc) string_wrapped = true;
			}
			bool pure = !seq.empty();
			std::vector<uint32_t> codes;
			for (const auto& l : seq) {
				if (l.nt() || l.is_null()) { pure = false; break; }
				codes.push_back(detail::terminal_code(l.t()));
			}
			if (pure) {
				any_literal_alt = true;
				bool alt_all_punct = true, alt_all_word = true,
					alt_all_quote = true, alt_any_alpha = false;
				for (uint32_t ch : codes) {
					bool word = detail::terminal_is_word<T>(ch);
					if (!word) alt_all_word = false;
					else alt_all_punct = false;
					if (detail::terminal_is_alpha<T>(ch))
						alt_any_alpha = true;
					if (ch != '"' && ch != '\'')
						alt_all_quote = false;
				}
				uint32_t alt_type = no_type;
				if (alt_all_quote) alt_type = type_index("string");
				else if (alt_all_punct) alt_type = type_index("operator");
				else if (alt_any_alpha && alt_all_word
					&& codes.size() >= 2)
					alt_type = type_index("keyword");
				if (first_lit_type == no_type)
					first_lit_type = alt_type;
			} else all_alts_literal = false;
		} else all_alts_literal = false;
	}

	if (!has_alt) return no_type;

	if (string_wrapped) return type_index("string");

	if (all_alts_literal && any_literal_alt && first_lit_type != no_type)
		return first_lit_type;

	std::set<size_t> visited;
	if (produces_digit_class(g, nt_id, visited))
		return type_index("number");

	return no_type;
}

// Matches a nonterminal name against known heuristic patterns, or no_type.
template <typename T>
inline uint32_t basic_token_classifier<T>::classify_by_name(
	const std::string& name) const
{
	// Suffix matches (checked first -- more specific).
	struct { const char* suffix; const char* type; } suffixes[] = {
		{"_kw",      "keyword"},
		{"keyword",  "keyword"},
		{"_op",      "operator"},
		{"operator", "operator"},
		{"_comment", "comment"},
		{"comment",  "comment"},
		{"_string",  "string"},
		{"_str",     "string"},
		{"string",   "string"},
		{"_num",     "number"},
		{"number",   "number"},
		{"integer",  "number"},
		{"decimal",  "number"},
		{"_digit",   "number"},
		{"digits",   "number"},
		{"_int",     "number"},
		{"_type",    "type"},
		{"type",     "type"},
		{"_char",    "string"},
		{"_literal", "keyword"},
		{"_const",   "keyword"},
		{"_sym",     "keyword"},
		{"_dir",     "keyword"},
		{"_cmd",     "keyword"},
		{"_delim",   "keyword"},  // delimiter-like but not operator
		{"_sep",     "keyword"},
		{"_paren",   "keyword"},
	};
	for (auto& s : suffixes) {
		size_t slen = std::strlen(s.suffix);
		if (name.size() >= slen && name.compare(
			name.size() - slen, slen, s.suffix) == 0)
			return type_index(s.type);
	}

	// Prefix matches.
	struct { const char* prefix; const char* type; } prefixes[] = {
		{"kw_",       "keyword"},
		{"keyword_",  "keyword"},
		{"op_",       "operator"},
		{"operator_", "operator"},
		{"comment_",  "comment"},
		{"string_",   "string"},
		{"str_",      "string"},
		{"num_",      "number"},
		{"int_",      "number"},
		{"digit_",    "number"},
		{"type_",     "type"},
	};
	for (auto& p : prefixes) {
		size_t plen = std::strlen(p.prefix);
		if (name.size() >= plen && name.compare(0, plen, p.prefix) == 0)
			return type_index(p.type);
	}

	// Exact matches.
	struct { const char* exact; const char* type; } exacts[] = {
		{"str",        "string"},
		{"q_str",      "string"},
		{"identifier", "variable"},
		{"name",       "variable"},
		{"sym",        "variable"},
		{"symbol",     "variable"},
		{"variable",   "variable"},
		{"var",        "variable"},
		{"id",         "variable"},
		{"ident",      "variable"},
		{"null",       "keyword"},
		// Common structural nonterminal names that carry semantic type meaning.
		{"object",     "type"},
		{"array",      "type"},
		{"tuple",      "type"},
		{"struct",     "type"},
		{"enum",       "type"},
		{"union",      "type"},
		{"class",      "type"},
		{"interface",  "type"},
		{"record",     "type"},
		{"message",    "type"},
		{"field",      "variable"},
		{"member",     "variable"},
		{"property",   "variable"},
		{"attribute",  "variable"},
		{"key",        "variable"},
		{"value",      "variable"},
		{"pair",       "variable"},
		{"entry",      "variable"},
		{"item",       "variable"},
		{"element",    "variable"},
		{"expr",       "variable"},
		{"term",       "variable"},
		{"factor",     "variable"},
		{"statement",  "variable"},
		{"block",      "variable"},
		{"body",       "variable"},
		{"start",      "keyword"},
		{"main",       "keyword"},
		{"program",    "keyword"},
	};
	for (auto& e : exacts) {
		if (name == e.exact) return type_index(e.type);
	}

	return no_type;
}

template <typename T>
inline void basic_token_classifier<T>::init(const grammar<char, T>& g,
	const nonterminals<char, T>& nts, bool heuristics,
	std::string& diagnostics)
{
	nt_to_type_.clear();
	char_class_nts_.clear();
	digit_class_nts_.clear();
	transparent_nts_.clear();
	patterns_.clear();

	static const std::set<std::string> cc_names = {
		"alnum", "alpha", "blank", "cntrl", "digit", "graph",
		"lower", "printable", "punct", "space", "upper", "xdigit",
		"eof", "any", "ascii",
		"unicode_alnum", "unicode_alpha", "unicode_blank",
		"unicode_cntrl", "unicode_digit", "unicode_graph",
		"unicode_lower", "unicode_printable", "unicode_punct",
		"unicode_space", "unicode_upper", "unicode_xdigit",
		"unicode_xid_start", "unicode_xid_continue"
	};
	static const std::set<std::string> digit_cc_names = {
		"digit", "xdigit", "unicode_digit", "unicode_xdigit"
	};

	// Pass 1, structure, always: membership only, no types assigned.
	for (size_t i = 0; i < nts.size(); ++i) {
		std::string name = nts.get(i);
		if (cc_names.count(name)) char_class_nts_.insert(i);
		if (digit_cc_names.count(name)) digit_class_nts_.insert(i);
		if (name.size() >= 4 && name[0] == '_' && name[1] == '_'
			&& (name[2] == 'E' || name[2] == 'B'
				|| name[2] == 'N')
			&& name[3] == '_')
			transparent_nts_.insert(i);
	}

	// Pass 2, heuristics, only when enabled.
	if (heuristics) {
		for (size_t i = 0; i < nts.size(); ++i) {
			std::string name = nts.get(i);
			if (name.empty()) continue;
			if (char_class_nts_.count(i)) {
				nt_to_type_[i] = digit_class_nts_.count(i)
					? type_index("number") : default_type();
				continue;
			}
			uint32_t ty = classify_by_name(name);
			if (ty == no_type) ty = classify_by_content(g, i);
			nt_to_type_[i] = (ty == no_type) ? default_type() : ty;
		}
	}

	// Pass 3, @highlight, always, last: author intent beats heuristics.
	auto is_name_glob = [](const std::string& s) {
		if (s.empty()) return false;
		if (!(std::isalpha((unsigned char)s[0])
			|| s[0] == '_' || s[0] == '*'))
			return false;
		// x::word names a rule of a file used as x
		for (size_t i = 0; i != s.size(); ++i) {
			const char c = s[i];
			if (c == ':' && s.compare(i, 2, "::") == 0
				&& i + 2 < s.size() && s[i + 2] != ':') ++i;
			else if (!(std::isalnum((unsigned char)c)
				|| c == '_' || c == '*'))
				return false;
		}
		return true;
	};
	for (auto& hl : g.opt().highlights) {
		uint32_t ti = type_index(hl.first);
		if (ti == no_type) continue;
		for (auto& pat : hl.second) {
			if (is_name_glob(pat)) {
				for (size_t i = 0; i < nts.size(); ++i) {
					std::string nm = nts.get(i);
					if (nm.empty()) continue;
					if (glob_match(pat, nm))
						nt_to_type_[i] = ti;
				}
				continue;
			}
			auto m = treemr::matcher_for<char, T>(nts, pat);
			if (!m.has_value()) {
				diagnostics += "invalid treemr pattern: "
					+ pat + "\n";
				continue;
			}
			patterns_.emplace_back(
				std::move(m).value(), ti);
		}
	}
}

template <typename T>
inline void basic_token_classifier<T>::apply_patterns(tref root,
	std::unordered_map<tref, uint32_t>& overrides) const
{
	if (!root) return;
	for (auto& pm : patterns_) {
		// every node the capture can bind gets the type, so each '.'
		// of a repetition does, not only the first
		auto matches = pm.first.search_each(root);
		for (auto& m : matches) {
			if (m.captures.empty()) {
				overrides[m.root] = pm.second;
				continue;
			}
			for (size_t i = 1; i <= m.captures.size(); ++i)
				for (tref n : m.template capture_nodes<
					pnode_type<char, T>>(i))
					overrides[n] = pm.second;
		}
	}
}

// --- syntax_highlighting ---

template <typename T>
inline basic_syntax_highlighting<T>::basic_syntax_highlighting(
	const std::string& grammar_src, std::optional<bool> heuristics)
{
	own_nts_ = std::make_unique<nonterminals<char, T>>();

	auto gr = tgf<char, T>::from_string(*own_nts_, grammar_src);
	std::ostringstream ss;
	gr.report().print(ss);
	diagnostics_ = ss.str();
	if (!gr.has_value()) return;
	own_g_ = std::make_unique<grammar<char, T>>(std::move(gr).value());
	own_g_->negation_cycles().print(ss);
	diagnostics_ = grammar_diagnostics_ = ss.str();
	own_p_ = std::make_unique<parser_type>(*own_g_,
		default_parser_options<char, T>());
	p_ = own_p_.get();
	nts_ = own_nts_.get();
	setup(heuristics);
	read_head();
}

template <typename T>
inline basic_syntax_highlighting<T>::basic_syntax_highlighting(
	parser_type& p, std::optional<bool> heuristics)
	: p_(&p), nts_(&p.get_grammar().get_nts())
{
	setup(heuristics);
	read_head();
}

template <typename T>
inline diagnostics::result<void> basic_syntax_highlighting<T>::set_option(
	std::string_view name, std::string_view text)
{
	diagnostics::result<void> r;
	if (!own_g_) return r.with_error(diagnostics::code::unsupported_operation,
		parser_strings::messages::highlight_option_needs_own_grammar);
	// the options bind the values of the grammar, not of the last text
	use_variant(default_variant_);
	if (!own_opts_) {
		auto opts = std::make_unique<options_repository>();
		{
			options_scope scope(*opts);
			if (!r.merge_ok(own_g_->bind_options())) return r;
		}
		own_opts_ = std::move(opts);
	}
	if (!r.merge_ok(own_opts_->set_text(name, text))) return r;
	own_p_ = std::make_unique<parser_type>(*own_g_,
		default_parser_options<char, T>());
	p_ = own_p_.get();
	classifier_ = classifier_type{};
	diagnostics_ = grammar_diagnostics_;
	setup(heuristics_arg_);
	read_head();
	return r;
}

template <typename T>
inline void basic_syntax_highlighting<T>::read_head() {
	namespace ps = parser_strings;
	const grammar<char, T>& g = p_->get_grammar();
	default_variant_ = g.opt().variant;
	head_start_ = SIZE_MAX;
	head_matcher_.reset();
	const auto& [rule, pattern] = g.opt().highlight_variant;
	if (rule.empty()) return;
	diagnostics::report rep;
	// a name in the table can be only a reference, with no production
	const std::optional<size_t> id = nts_->find(rule);
	bool defined = false;
	for (size_t i = 0; id && !defined && i != g.size(); ++i)
		defined = g(i).nt() && g(i).n() == *id;
	if (!defined) rep.warning(ps::messages::unknown_highlight_variant_rule,
		{ { ps::label::name, rule } });
	else if (auto m = treemr::matcher_for<char, T>(*nts_, pattern);
		!m.has_value())
			rep.append(std::move(m.report()));
	else {
		head_start_ = *id;
		head_matcher_.emplace(std::move(m).value());
	}
	std::ostringstream ss;
	rep.print(ss);
	diagnostics_ += ss.str();
}

template <typename T>
inline std::optional<std::string> basic_syntax_highlighting<T>::head_variant(
	const std::string& src, const std::optional<utf8_offsets>& offsets)
{
	using tree = typename parser_type::tree;
	if (!head_matcher_) return std::nullopt;
	typename parser_type::parse_options po;
	po.start = head_start_;
	po.report_syntax_error = false;
	auto r = p_->parse(src.c_str(), src.size(), po);
	if (!r.found) return std::nullopt;
	tref head = r.get_shaped_tree2(highlight_shaping_);
	treemr::match_result m;
	if (!head || !head_matcher_->search(head, m) || m.captures.empty())
		return std::nullopt;
	const trefs nodes = m.template capture_nodes<pnode_type<char, T>>(
		m.captures.size());
	if (nodes.empty()) return std::nullopt;
	const size_t s = byte_of(offsets, src,
		tree::get(nodes.front()).value.second[0]);
	const size_t e = byte_of(offsets, src,
		tree::get(nodes.back()).value.second[1]);
	if (s >= e) return std::nullopt;
	return src.substr(s, e - s);
}

template <typename T>
inline void basic_syntax_highlighting<T>::use_variant(const std::string& name)
{
	grammar<char, T>& g = p_->get_grammar();
	if (name.empty()) return;
	const size_t before = g.changes();
	if (g.set_variant(name).has_error() || g.changes() == before) return;
	// the classifier reads the enabled productions, and its diagnostics
	// are the ones of the build of the highlighter
	std::string kept = std::move(diagnostics_);
	setup(heuristics_arg_);
	diagnostics_ = std::move(kept);
}

template <typename T>
inline void basic_syntax_highlighting<T>::setup(
	std::optional<bool> heuristics)
{
	heuristics_arg_ = heuristics;
	const grammar<char, T>& g = p_->get_grammar();
	heuristics_ = heuristics.has_value()
		? *heuristics : g.opt().highlight_heuristics;
	classifier_.init(g, *nts_, heuristics_, diagnostics_);

	// Highlighting shaping disables all trimming and all user inlining.
	highlight_shaping_ = g.opt().shaping;
	highlight_shaping_.trim_terminals = false;
	highlight_shaping_.to_trim.clear();
	highlight_shaping_.to_trim_children.clear();
	highlight_shaping_.to_trim_children_terminals.clear();
	highlight_shaping_.dont_trim_terminals_of.clear();
	highlight_shaping_.to_inline.clear();

	good_ = true;
}

template <typename T>
inline size_t basic_syntax_highlighting<T>::nt_count() const {
	return nts_ ? nts_->size() : 0;
}

template <typename T>
inline std::string basic_syntax_highlighting<T>::get_nt_name(
	size_t id) const
{
	if (!nts_ || id >= nts_->size()) return "";
	return nts_->get(id);
}

template <typename T>
inline std::string basic_syntax_highlighting<T>::get_nt_type(
	size_t id) const
{
	if (!nts_ || id >= nts_->size()) return "";
	uint32_t ty = classifier_.classify(id);
	const auto& names = token_legend::token_type_names();
	if (ty == token_legend::no_type || ty >= names.size()) return "";
	return names[ty];
}

template <typename T>
inline size_t basic_syntax_highlighting<T>::byte_of(
	const std::optional<utf8_offsets>& offsets, const std::string& src,
	size_t tpos)
{
	if (!offsets) return tpos;
	return offsets->byte_of(tpos).value_or(src.size());
}

template <typename T>
inline bool basic_syntax_highlighting<T>::is_delimiter_char(char ch) {
	return ch != 0 && std::strchr(".,;:()[]{}", ch) != nullptr;
}

template <typename T>
inline uint32_t basic_syntax_highlighting<T>::utf16_units(
	const std::string& src, size_t a, size_t b)
{
	uint32_t units = 0;
	size_t i = a, n = src.size();
	if (b > n) b = n;
	while (i < b) {
		unsigned char c = static_cast<unsigned char>(src[i]);
		size_t adv; uint32_t u;
		if (c < 0x80)            { adv = 1; u = 1; } // ASCII
		else if ((c >> 5) == 0x6){ adv = 2; u = 1; } // 2-byte BMP
		else if ((c >> 4) == 0xE){ adv = 3; u = 1; } // 3-byte BMP
		else if ((c >> 3) == 0x1E){ adv = 4; u = 2; } // 4-byte: surrogate pair
		else                     { adv = 1; u = 1; } // stray byte
		if (i + adv > b) { units += static_cast<uint32_t>(b - i); break; }
		i += adv;
		units += u;
	}
	return units;
}

template <typename T>
inline std::vector<highlight_token>
	basic_syntax_highlighting<T>::split_runs(const std::string& src,
		const std::vector<run>& runs)
{
	const std::vector<size_t> line_offsets = line_starts(
		[&src](size_t i) { return src[i]; }, src.size());
	std::vector<highlight_token> out;
	for (const run& r : runs) {
		if (r.start >= r.end || r.type == token_legend::no_type)
			continue;
		size_t line = position_in(line_offsets, r.start).line - 1;
		// A token never spans a line: split at every line end and drop
		// it, "\n" or "\r\n".
		size_t pos = r.start;
		while (pos < r.end) {
			size_t line_end = src.size();
			if (line + 1 < line_offsets.size()) {
				line_end = line_offsets[line + 1] - 1;
				if (line_end > line_offsets[line]
					&& src[line_end - 1] == '\r')
					--line_end;
			}
			const size_t seg_end = std::min(r.end, line_end);
			if (seg_end > pos) {
				const uint32_t col = static_cast<uint32_t>(
					pos - line_offsets[line]);
				// Adjacent runs of one type on one line join.
				if (!out.empty() && out.back().type == r.type
					&& out.back().line == line
					&& out.back().end == pos)
					out.back().end = seg_end;
				else out.push_back({ pos, seg_end,
					static_cast<uint32_t>(line), col, r.type });
			}
			if (seg_end >= r.end) break;
			pos = line_offsets[line + 1]; // skip the line end
			++line;
		}
	}
	return out;
}

template <typename T>
inline void basic_syntax_highlighting<T>::extract_runs(tref root,
	const std::string& src, const std::optional<utf8_offsets>& offsets,
	std::vector<run>& out,
	const std::unordered_map<tref, uint32_t>& overrides) const
{
	using tree = typename parser_type::tree;

	if (!root) return;

	// Non-skipped ancestors with their type; the top types the next leaf.
	struct ctx_entry { tref node; uint32_t type; };
	std::vector<ctx_entry> ctx;
	static constexpr size_t no_parent = static_cast<size_t>(-1);

	// Run-merging state: adjacent same-type terminals under the same parent join.
	struct run_state { uint32_t type; size_t start; size_t end;
		size_t parent_nt; bool active = false; } cur;

	// Strings and comments are opaque: every terminal inside one takes that type.
	const uint32_t string_idx  = token_legend::type_index("string");
	const uint32_t comment_idx = token_legend::type_index("comment");
	int opaque_string = 0, opaque_comment = 0;
	auto eff_type = [&]() -> uint32_t {
		if (opaque_string  > 0) return string_idx;
		if (opaque_comment > 0) return comment_idx;
		if (ctx.empty()) return token_legend::no_type;
		return ctx.back().type;
	};
	auto parent_nt = [&]() -> size_t {
		return ctx.empty() ? no_parent
			: tree::get(ctx.back().node).value.first.n();
	};

	auto flush = [&]() {
		if (!cur.active) return;
		out.push_back({ cur.type, cur.start, cur.end });
		cur.active = false;
	};

	// Extend the current run if it continues one, else flush it and
	// start a new one.
	auto merge_or_start = [&](uint32_t ty, size_t s, size_t e, size_t pnt) {
		if (cur.active && cur.type == ty
			&& cur.parent_nt == pnt && cur.end == s)
			cur.end = e;
		else {
			flush();
			cur = {ty, s, e, pnt, true};
		}
	};

	// An unassigned character: bracket/separator punctuation is a
	// delimiter, else an operator. A code point above ASCII is a letter.
	auto infer = [](uint32_t c) -> uint32_t {
		if (c >= 0x80 && !std::is_same_v<T, char>)
			return token_legend::no_type;
		const char ch = static_cast<char>(c);
		if (is_delimiter_char(ch))
			return token_legend::type_index("delimiter");
		if (!charclasses::isspace<char>(ch)
			&& !std::isalnum(static_cast<unsigned char>(ch))
			&& ch != '_')
			return token_legend::type_index("operator");
		return token_legend::no_type;
	};

	auto enter = [&](tref node, tref /*parent*/) -> bool {
		const auto& n = tree::get(node);
		if (n.is_nt()) {
			size_t nt = n.value.first.n();
			auto oit = overrides.find(node);
			bool overridden = oit != overrides.end();
			uint32_t ty = overridden ? oit->second
				: classifier_.classify(nt);
			// An override must reach the leaves, even under a transparent node.
			bool skipped = !overridden
				&& classifier_.is_skipped_parent(nt);
			if (!skipped) {
				ctx.push_back({node, ty});
				if (ty == string_idx)  ++opaque_string;
				else if (ty == comment_idx) ++opaque_comment;
			}
			// A childless nonterminal (e.g. a char class match)
			// emits a token for its own span.
			if (n.children_size() == 0) {
				size_t s = byte_of(offsets, src, n.value.second[0]);
				size_t e = byte_of(offsets, src, n.value.second[1]);
				if (s < e) {
					size_t pnt = parent_nt();
					uint32_t t = eff_type();
					if (t == token_legend::no_type
						&& heuristics_)
						t = infer(static_cast<unsigned char>(
							src[s]));
					merge_or_start(t, s, e, pnt);
				}
			}
			return true;
		}

		// Terminal leaf.
		size_t s = byte_of(offsets, src, n.value.second[0]);
		size_t e = byte_of(offsets, src, n.value.second[1]);
		if (s >= e) return true; // skip null/epsilon

		const uint32_t code = detail::terminal_code(n.value.first.t());
		// Whitespace is not a token, except as content inside a string/comment.
		if (code < 0x80
			&& charclasses::isspace<char>(static_cast<char>(code))
			&& opaque_string == 0 && opaque_comment == 0)
			return true;

		size_t pnt = parent_nt();
		uint32_t ty = token_legend::no_type;
		auto oit = overrides.find(node);
		if (oit != overrides.end()) ty = oit->second;
		else ty = eff_type();

		// With heuristics on and no ancestor type, infer from the character itself.
		if (ty == token_legend::no_type && heuristics_) ty = infer(code);

		merge_or_start(ty, s, e, pnt);
		return true;
	};

	auto leave = [&](tref node, tref) {
		const auto& n = tree::get(node);
		if (n.is_nt()) {
			size_t nt = n.value.first.n();
			auto oit = overrides.find(node);
			bool overridden = oit != overrides.end();
			uint32_t ty = overridden ? oit->second
				: classifier_.classify(nt);
			bool skipped = !overridden
				&& classifier_.is_skipped_parent(nt);
			// Adjacent same-type siblings still merge across this boundary in enter().
			if (!skipped) {
				if (!ctx.empty()) ctx.pop_back();
				if (ty == string_idx && opaque_string > 0)
					--opaque_string;
				else if (ty == comment_idx
					&& opaque_comment > 0)
					--opaque_comment;
			}
		}
	};

	auto all_pass = [](tref) { return true; };
	auto noop     = [](tref, tref) {};

	pre_order<pnode_type<char, T>>(root).visit(
		enter, all_pass, leave, noop);
	flush();
}

template <typename T>
inline void basic_syntax_highlighting<T>::fallback_runs(
	const std::string& src, size_t offset, std::vector<run>& out)
{
	size_t i = offset;
	size_t n = src.size();

	while (i < n) {
		unsigned char c = static_cast<unsigned char>(src[i]);

		// Whitespace.
		if (charclasses::isspace<char>(static_cast<char>(c))) {
			++i;
			continue;
		}

		// Quote -> string: span to the matching quote, or to end of
		// line if unterminated.
		if (c == '"' || c == '\'') {
			char q = static_cast<char>(c);
			size_t start = i;
			++i;
			while (i < n && src[i] != q && src[i] != '\n') {
				if (src[i] == '\\' && i + 1 < n
					&& src[i + 1] != '\n') ++i;
				++i;
			}
			if (i < n && src[i] == q) ++i; // closing quote
			out.push_back({ token_legend::type_index("string"),
				start, i });
			continue;
		}

		// Digits -> number.
		if (std::isdigit(c)) {
			size_t start = i;
			while (i < n && std::isdigit(
				static_cast<unsigned char>(src[i]))) ++i;
			out.push_back({ token_legend::type_index("number"),
				start, i });
			continue;
		}

		// Alpha or underscore -> variable (the neutral default).
		if (std::isalpha(c) || c == '_') {
			size_t start = i;
			while (i < n && (std::isalnum(
				static_cast<unsigned char>(src[i]))
				|| src[i] == '_')) ++i;
			out.push_back({ token_legend::default_type(), start, i });
			continue;
		}

		// Punctuation: separators and brackets -> delimiter, the rest -> operator.
		size_t start = i;
		char pc = static_cast<char>(c);
		++i;
		out.push_back({ token_legend::type_index(
			is_delimiter_char(pc) ? "delimiter" : "operator"),
			start, i });
	}
}

template <typename T>
inline std::vector<highlight_token> basic_syntax_highlighting<T>::collect(
	const std::string& src, diagnostics::report* rep)
{
	namespace ps = parser_strings;
	std::vector<run> runs;
	std::optional<utf8_offsets> offsets;
	if constexpr (!std::is_same_v<T, char>) offsets.emplace(src);
	std::optional<std::string> head = head_variant(src, offsets);
	if (head && !p_->get_grammar().opt().variants.contains(*head)) {
		diagnostics::report warnings;
		warnings.warning(ps::messages::unknown_variant,
			{ { ps::label::name, *head } });
		// a print marks its nodes, so the copy goes to rep before it
		if (rep) rep->append(warnings);
		std::ostringstream ss;
		// an editor panel shows no terminal colors
		warnings.print(ss, term::colors(false));
		text_diagnostics_ = ss.str();
		head.reset();
	}
	// a grammar with no head rule keeps the variant that its host selects
	if (head_matcher_) use_variant(head ? *head : default_variant_);
	auto tree_runs = [&](typename parser_type::result& r) {
		tref tree = r.get_shaped_tree2(highlight_shaping_);
		std::unordered_map<tref, uint32_t> overrides;
		classifier_.apply_patterns(tree, overrides);
		extract_runs(tree, src, offsets, runs, overrides);
	};

	auto result = p_->parse(src.c_str(), src.size());
	if (!result.found) {
		// Only advance the fallback start past a prefix that actually parsed.
		const size_t err_loc = result.parse_error.loc;
		const size_t err_byte = err_loc == SIZE_MAX ? 0
			: byte_of(offsets, src, err_loc);
		size_t suffix_start = 0;
		// An error at the end of the input would just repeat the failed parse.
		if (err_byte > 0 && err_byte < src.size()) {
			auto prefix_result = p_->parse(src.c_str(), err_byte);
			if (prefix_result.found) {
				tree_runs(prefix_result);
				suffix_start = err_byte;
			}
		}
		// Fallback for everything past the parsed prefix.
		fallback_runs(src, suffix_start, runs);
	} else tree_runs(result);

	return split_runs(src, runs);
}

template <typename T>
inline diagnostics::result<std::vector<highlight_token>>
	basic_syntax_highlighting<T>::byte_tokens(const std::string& src)
{
	diagnostics::result<std::vector<highlight_token>> r;
	text_diagnostics_.clear();
	if (!good_) return r.with_error(diagnostics::code::no_grammar);
	if (src.empty()) return r.with_value(std::vector<highlight_token>{});
	auto tokens = collect(src, &r.report());
	return r.with_value(std::move(tokens));
}

template <typename T>
inline std::vector<uint32_t> basic_syntax_highlighting<T>::get_tokens(
	const std::string& src)
{
	text_diagnostics_.clear();
	if (!good_ || src.empty()) return {};
	const std::vector<highlight_token> tokens = collect(src, nullptr);

	// Delta-encode into the VS Code wire format, with UTF-16 columns.
	const std::vector<size_t> line_offsets = line_starts(
		[&src](size_t i) { return src[i]; }, src.size());
	std::vector<uint32_t> data;
	uint32_t prev_line = 0, prev_col = 0;
	for (const auto& t : tokens) {
		const size_t line_start = line_offsets[t.line];
		const uint32_t col = utf16_units(src, line_start, t.start);
		const uint32_t len = utf16_units(src, t.start, t.end);
		uint32_t dline = t.line - prev_line;
		uint32_t dcol  = (dline == 0) ? (col - prev_col) : col;
		data.push_back(dline);
		data.push_back(dcol);
		data.push_back(len);
		data.push_back(t.type);
		data.push_back(0);
		prev_line = t.line;
		prev_col  = col;
	}
	return data;
}

} // namespace idni

#endif // __IDNI__PARSER__SYNTAX_HIGHLIGHTING_TMPL_H__
