// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__SYNTAX_HIGHLIGHTING_H__
#define __IDNI__PARSER__SYNTAX_HIGHLIGHTING_H__

#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <unordered_map>

#include "parser.h"
#include "recoders.h"
#include "format/treemr/treemr.h"
#include "utility/diagnostics.h"
#include "utility/options.h"
#include "utility/term_colors.h"
#include "utility/text_position.h"
#include "utility/utf8_offsets.h"

namespace idni {

// A single semantic token with its position and classification.
struct extracted_token
{
	uint32_t line;         // 0-based line in the document
	uint32_t col;          // column in the document's position unit
	uint32_t length;       // length of the token in position units
	uint32_t token_type;   // index into the legend
	uint32_t modifiers;    // bitmask, currently 0
};

/// A token in bytes of the source: [start, end), its 0-based line, its
/// column in bytes from the start of the line, and its type index in the
/// legend. A token never spans a line end.
struct highlight_token
{
	size_t start;
	size_t end;
	uint32_t line;
	uint32_t col;
	uint32_t type;
};

// The token types and modifiers in legend order, for every terminal type.
struct token_legend
{
	// Look up a token type index by name (e.g. "keyword" -> 0), or no_type.
	static uint32_t type_index(const std::string& name);
	// The neutral fallback type index ("variable").
	static uint32_t default_type();

	// Sentinel returned when nothing classified the nonterminal.
	static constexpr uint32_t no_type = 0xffffffffu;

	// Token type names in legend order (index -> name).
	static const std::vector<std::string>& token_type_names();
	static const std::vector<std::string>& token_modifier_names();

	/// The terminal color of the token type @p type, DEFAULT for no_type.
	static term::color type_color(uint32_t type);
};

/// @p src with the terminal color of each token of @p tokens, which are in
/// the order of the source. The bytes between tokens keep no color.
std::string colored_text(const std::string& src,
	const std::vector<highlight_token>& tokens, const term::colors& tc);

// Maps nonterminal ids to token type indices via structure, heuristics and @highlight.
template <typename T = char>
struct basic_token_classifier : token_legend
{
	// Build the classifier from a compiled grammar and its nonterminals.
	void init(const grammar<char, T>& g,
		const nonterminals<char, T>& nts, bool heuristics,
		std::string& diagnostics);

	// Return the token type index for a nonterminal id, or no_type.
	uint32_t classify(size_t nt_id) const;

	// A later pattern overwrites an earlier one on the same node.
	void apply_patterns(tref root,
		std::unordered_map<tref, uint32_t>& overrides) const;

	// Return true if the nonterminal is a character class function.
	bool is_char_class_nt(size_t nt_id) const;

	// Return true if the nonterminal is transparent.
	bool is_transparent_nt(size_t nt_id) const;

	// Return true if a terminal under this nonterminal should classify via its own ancestor instead.
	bool is_skipped_parent(size_t nt_id) const {
		return is_transparent_nt(nt_id) || classify(nt_id) == no_type;
	}

	// True if name matches pat, where pat may contain '*' wildcards.
	static bool glob_match(const std::string& pat, const std::string& name);

private:
	std::map<size_t, uint32_t> nt_to_type_;
	std::set<size_t> char_class_nts_;
	std::set<size_t> digit_class_nts_;
	std::set<size_t> transparent_nts_;

	// Compiled treemr patterns in declaration order, each with its type.
	std::vector<std::pair<treemr::matcher<pnode_type<char, T>>,
		uint32_t>> patterns_;

	// Classify by nonterminal name (suffix/prefix/exact patterns), or no_type.
	uint32_t classify_by_name(const std::string& name) const;

	// Classify by what the nonterminal's productions actually produce, or no_type.
	uint32_t classify_by_content(const grammar<char, T>& g,
		size_t nt_id) const;

	// True if nt_id produces a digit/xdigit character class.
	bool produces_digit_class(const grammar<char, T>& g,
		size_t nt_id, std::set<size_t>& visited) const;

	// Quote char that delimits l, if l is a quote terminal or an all-quote nonterminal, else 0.
	char boundary_quote(const grammar<char, T>& g,
		const lit<char, T>& l) const;
};

using token_classifier = basic_token_classifier<char>;

// Extracts semantic tokens from source text with a TGF grammar and its parser.
template <typename T = char>
struct basic_syntax_highlighting
{
	using parser_type = parser<char, T>;
	using classifier_type = basic_token_classifier<T>;

	// Compile a TGF grammar; heuristics overrides the grammar's own @highlight auto setting.
	explicit basic_syntax_highlighting(const std::string& grammar_src,
		std::optional<bool> heuristics = std::nullopt);

	/// Use @p p and its grammar, with no second compile. @p p must live
	/// as long as this object.
	explicit basic_syntax_highlighting(parser_type& p,
		std::optional<bool> heuristics = std::nullopt);

	bool good() const { return good_; }
	const std::string& diagnostics() const { return diagnostics_; }
	/// The printed warnings of the last text of get_tokens() or
	/// byte_tokens(), with no colors, or empty.
	const std::string& text_diagnostics() const {
		return text_diagnostics_;
	}

	/// Set the grammar option @p name from @p text, as `--<name> <text>`
	/// of the tgf tool does, and build the parser again. A grammar of
	/// another parser keeps the options of that parser, so it gives an error.
	diagnostics::result<void> set_option(std::string_view name,
		std::string_view text);

	// Parse source text and return delta-encoded semantic tokens (VS Code wire format).
	std::vector<uint32_t> get_tokens(const std::string& src);

	/// The tokens of @p src in bytes, in the order of the source. An input
	/// that does not parse gives the tokens of its parsed part and the
	/// fallback tokens. A highlighter with no grammar gives an error. A
	/// head variant that the grammar does not define gives a warning.
	diagnostics::result<std::vector<highlight_token>> byte_tokens(
		const std::string& src);

	// Legend-defining ordered lists.
	static const std::vector<std::string>& get_token_types()
		{ return token_legend::token_type_names(); }
	static const std::vector<std::string>& get_token_modifiers()
		{ return token_legend::token_modifier_names(); }

	// Number of nonterminals in the compiled grammar.
	size_t nt_count() const;

	// Debug: nonterminal name for an id.
	std::string get_nt_name(size_t id) const;

	// Debug: token type name for a nonterminal id, or "" for no_type.
	std::string get_nt_type(size_t id) const;

private:
	// a run of one type in bytes, before the split at line ends
	struct run { uint32_t type; size_t start; size_t end; };

	// the own grammar binds here, so two highlighters share no option
	std::unique_ptr<options_repository> own_opts_;
	std::unique_ptr<nonterminals<char, T>> own_nts_;
	std::unique_ptr<grammar<char, T>> own_g_;
	std::unique_ptr<parser_type> own_p_;
	parser_type* p_ = nullptr;
	const nonterminals<char, T>* nts_ = nullptr;
	classifier_type classifier_;
	std::string diagnostics_;
	std::string text_diagnostics_;
	// the diagnostics of the grammar compile, before setup() adds its own
	std::string grammar_diagnostics_;
	bool good_ = false;
	bool heuristics_ = false;
	std::optional<bool> heuristics_arg_;

	// Shaping for highlighting: all trimming and all inlining are disabled.
	shaping_options highlight_shaping_;

	// the variant of a text with no head variant
	std::string default_variant_;
	// the start and the matcher of `highlight-variant`, when it is set
	size_t head_start_ = SIZE_MAX;
	std::optional<treemr::matcher<pnode_type<char, T>>> head_matcher_;

	// The classifier and the shaping of the grammar of p_.
	void setup(std::optional<bool> heuristics);

	// The default variant and the head of `highlight-variant`, with a
	// warning in diagnostics_ for a bad head rule or pattern.
	void read_head();

	// The text of the last capture of the first match in the head tree.
	std::optional<std::string> head_variant(const std::string& src,
		const std::optional<utf8_offsets>& offsets);

	// Switch the grammar to the variant @p name, and set the classifier
	// up again after a real switch.
	void use_variant(const std::string& name);

	// The one walk of both token forms: the runs of src in bytes, split
	// at each line end and merged, in the order of the source. A head
	// variant that the grammar does not define is a warning in @p rep.
	std::vector<highlight_token> collect(const std::string& src,
		diagnostics::report* rep);

	// A tree position counts terminals, a token counts bytes. Char
	// terminals have no offsets, because they are the bytes.
	static size_t byte_of(const std::optional<utf8_offsets>& offsets,
		const std::string& src, size_t tpos);

	// Count UTF-16 code units in the byte range src[a, b).
	static uint32_t utf16_units(const std::string& src,
		size_t a, size_t b);

	// Split the runs at each line end, drop a no_type run and merge
	// adjacent runs of one type on one line.
	static std::vector<highlight_token> split_runs(
		const std::string& src, const std::vector<run>& runs);

	// Walk the shaped parse tree and extract runs, honoring overrides.
	void extract_runs(tref root, const std::string& src,
		const std::optional<utf8_offsets>& offsets, std::vector<run>& out,
		const std::unordered_map<tref, uint32_t>& overrides) const;

	// Character-class-based tokenization for an unparsed suffix.
	static void fallback_runs(const std::string& src, size_t offset,
		std::vector<run>& out);

	// True for one of the delimiter punctuation characters .,;:()[]{}.
	static bool is_delimiter_char(char ch);
};

using syntax_highlighting = basic_syntax_highlighting<char>;

} // namespace idni

#include "syntax_highlighting.tmpl.h"

#endif // __IDNI__PARSER__SYNTAX_HIGHLIGHTING_H__
