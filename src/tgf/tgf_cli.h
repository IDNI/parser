// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TGF__TGF_CLI_H__
#define __IDNI__PARSER__TGF__TGF_CLI_H__

#include <functional>
#include <istream>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "utility/diagnostics.h"
#include "utility/options.h"
#include "utility/repl_json.h"
#include "format/json/json.h"
#include "tgf_repl_parser.generated.h"
#include "tgf_repl_evaluator_base.h"
#include "tgf_cli_options.h"

namespace idni {

/// TGF entry point
int tgf_run(int argc, char** argv);

/// The main of the tgf program. Only main calls it, because on Windows it
/// reads the arguments from the command line of the process.
int tgf_main(int argc, char** argv);

/// The evaluator of repl<> and repl_ftxui<> that runs each statement on a
/// grammar it loads itself.
struct tgf_repl_evaluator : tgf_repl_evaluator_base {
	using parser_type = tgf_repl_parser::parser_type;
	using char_type = parser_type::char_type;
	using terminal_type = parser_type::terminal_type;
	using nonterminals_type = nonterminals<char_type, terminal_type>;
	using grammar_type = parser_type::grammar_type;
	using tree = tgf_repl_parser::tree;
	/// The texts of the used files of a grammar by their logical names
	using source_map = std::map<std::string, std::string>;
	using identity_map = std::map<std::string, std::string>;

	explicit tgf_repl_evaluator(std::string tgf_file);
	tgf_repl_evaluator(std::string tgf_file, options opt);
	/// Construct an evaluator with no grammar loaded. A later load
	/// installs one.
	explicit tgf_repl_evaluator(options opt);
	tgf_repl_evaluator(parser_type& parser,
		std::string grammar_filename,
		std::string grammar_source);
	tgf_repl_evaluator(parser_type& parser,
		std::string grammar_filename,
		std::string grammar_source,
		options opt);
	/// A built-in grammar with the texts of its used files, so gen of
	/// the grammar reads no file.
	tgf_repl_evaluator(parser_type& parser,
		std::string grammar_filename,
		std::string grammar_source,
		source_map sources,
		options opt);
	/// Unbinds the grammar options, also of a grammar it does not own,
	/// and the options of tgf_repl_option_set().
	~tgf_repl_evaluator();
	tgf_repl_evaluator(const tgf_repl_evaluator&) = delete;
	tgf_repl_evaluator& operator=(const tgf_repl_evaluator&) = delete;

	[[nodiscard]] bool good() const noexcept { return p_ != nullptr; }
	/// True when a grammar is loaded.
	[[nodiscard]] bool has_grammar() const noexcept
		{ return grammar_loaded; }
	/// Report "no grammar loaded" and return false when no grammar is
	/// loaded. Commands that need productions call this first.
	bool require_grammar();
	/// Add the negation cycles of the grammar, with its current variant,
	/// to the report.
	void report_negation_cycles();
	/// True when the grammar has a negation cycle on the empty string.
	[[nodiscard]] bool has_negation_cycle_error() const;

	parser_type& p() { return *p_; }
	const parser_type& p() const { return *p_; }
	grammar_type& g() { return p().get_grammar(); }
	const grammar_type& g() const { return p().get_grammar(); }

	[[nodiscard]] const std::string& filename() const noexcept;
	[[nodiscard]] const std::string& source() const noexcept;
	/// The text of the loaded grammar: the stored source, or the bytes of
	/// the grammar file. Empty when no grammar is loaded. A server sends
	/// it to a session child so the child starts with the same grammar.
	[[nodiscard]] std::string grammar_text() const;
	/// The texts of the used files of the loaded grammar. A server sends
	/// them with grammar_text(), so a child loads them with no file read.
	[[nodiscard]] const source_map& grammar_sources() const noexcept;
	/// The files that the load of the grammar read: the identity of each
	/// text by its logical name, the main text with an empty name. Empty
	/// for a load from text.
	[[nodiscard]] const identity_map& grammar_identities() const noexcept;
	/// Mark the stored text of the loaded grammar as the source of a
	/// reload, so a reload reads no file. A built-in grammar keeps its own
	/// source. The grammar name stays.
	void make_grammar_source_backed();
	/// The start option of the grammar. Empty with no grammar.
	[[nodiscard]] std::string start_symbol() const;
	[[nodiscard]] bool has_fixed_grammar() const noexcept;

	/// Random id of the server session, empty in a standalone run. A
	/// non-empty id adds the hello.session field.
	std::string session_id{};

	/// Mark this evaluator as a server session: JSON only, no terminal
	/// colors, no file paths, and the given session id.
	void begin_server_session(const std::string& id);

	/// True when the option @p name exists and a REPL and a session see
	/// it: its owner is one of tgf_session_owners.
	[[nodiscard]] bool session_option(std::string_view name) const;

	bool reload(const std::string& new_tgf_file);

	/// Load a grammar from text and adopt it. @p name is a label for the
	/// grammar in state and hello. @p sources holds the texts of its used
	/// files. A later reload reloads the stored texts.
	bool load_source(const std::string& name, const std::string& text,
		source_map sources = {});
	/// Load a grammar file and adopt it, without printing. On success
	/// tgf_filename names @p filename.
	bool load_file(const std::string& filename);
	/// Load a grammar from the bytes of @p filename and keep those bytes
	/// as the source. A server uses this so a session and a reload see the
	/// bytes of the load, not a later change of the file.
	bool load_file_source(const std::string& filename);
	/// Data of the load command from source text: {"grammar", "loaded"}.
	tref load_source_data(const std::string& name,
		const std::string& text, source_map sources = {});
	/// Data of the reload command: reload the stored text of a
	/// source-backed grammar, else the file @p filename. No data when a
	/// fixed grammar or the path rule refuses it.
	tref reload_data(const std::string& filename);

	/// Run one statement and return its data. Writes nothing to cout or
	/// cerr; errors and warnings go into the returned report.
	cmd_result run(const trv& n);
	/// Run one request text and return the data of each statement.
	/// Call it inside a json gc_pause when another thread can run a gc.
	eval_result run(const std::string& src);
	/// Run parse, parse file or load with @p argument as it is. No REPL
	/// text comes between, so a '#', a quote or a line end stays data.
	cmd_result run(size_t nt, std::string_view argument);

	/// Every session option and its value as one object, in the order
	/// of the declaration.
	tref option_values() const;

	/// Data of parse: the parts of @p r that the print options select.
	tref parsed(parser_type::result& r);
	/// With @p on, a parse keeps its tree for render_text() and not as
	/// the JSON member "tree" of its data.
	void print_tree_as_text(bool on) { tree_as_text_ = on; }
	tref parse(const char* input, size_t size);
	tref parse(std::istream& instream);
	tref parse(const std::string& infile);

	/// Data of get: the option @p name, or every option when it is empty.
	tref get_cmd(std::string_view name);
	/// Data of set: write the text @p text to the option @p name.
	tref set_cmd(std::string_view name,
		std::string_view text);
	/// Data of set: write @p v to the option @p name.
	tref set_option(std::string_view name,
		idni::option_value v);
	/// Data of add or delete: the entries of the list text @p text.
	tref list_cmd(std::string_view name,
		std::string_view text, bool add);
	/// Data of add or delete: add @p entries to the list option @p name,
	/// or remove them.
	tref edit_option_list(std::string_view name,
		const idni::option_list& entries, bool add);
	/// Data of toggle, enable and disable: the flag @p name gets
	/// @p update of its value.
	tref flag_cmd(std::string_view name,
		const std::function<bool(bool)>& update);
	/// True when @p name is a session option of the kind @p kind, or of
	/// any kind without one. Else an error goes to report.
	bool option_of_kind(std::string_view name,
		std::optional<option_kind> kind);

	const shaping_options& shaping() const;
	/// The parse options of a parse of the loaded grammar.
	parser_type::parse_options build_parse_options() const;

	/// Bind the loaded grammar to options(), with no value of the grammar
	/// loaded before it.
	void bind_grammar_options();
	/// Write a grammar option through options(). An error goes to report.
	void set_grammar_option(std::string_view name, idni::option_value v);
	/// Declare tgf_repl_option_set() and bind it to the fields of opt.
	void bind_repl_options();
	/// Declare parser_option_set() and give each parse option its default,
	/// before the first parser of the evaluator binds.
	void reset_parse_options();
	/// Declare grammar_option_set() and give each option of the owner load
	/// its default, before the first load of the evaluator.
	void reset_load_options();
	/// The option values that argv gave, written again after each load.
	void set_argv_values(
		std::vector<std::pair<std::string, option_value>> values);
	/// Write the argv values of the owner grammar to the current
	/// repository. An error goes to report.
	void write_argv_values();

	std::string nt_name(size_t id) const;

	/// One string for the production at index @p p, with no colors and
	/// no node ids, for example "expr => expr '+' term.".
	std::string production_string(size_t p) const;
	/// One entry of the production_ids array that parallels a
	/// productions array: index, head id, conjunct literal ids, guard
	/// and conjunctive.
	tref production_id_entry(size_t p) const;
	/// The {key: @p symbol, "productions", "production_ids"} data of the
	/// productions @p ps.
	tref productions_value(const char* key,
		const std::string& symbol, const std::set<size_t>& ps) const;

private:
	bool fixed_grammar = false;
	bool grammar_loaded = false;
	/// True when the options of tgf_repl_option_set() are bound to opt.
	bool repl_options_bound = false;
	/// True when the grammar came from stored text, not a file.
	bool grammar_from_source = false;
	std::string tgf_filename;
	std::string grammar_source;
	source_map used_sources;
	identity_map source_identities;

	std::unique_ptr<nonterminals_type> owned_nts;
	std::unique_ptr<grammar_type> owned_g;
	std::unique_ptr<parser_type> owned_p;
	parser_type* p_ = nullptr;
	/// The option values that argv gave, in argv order.
	std::vector<std::pair<std::string, option_value>> argv_values;
	/// True once argv is written, so a load knows its variant.
	bool argv_written = false;
	/// Build the grammar of @p text and @p sources, or of the file @p name,
	/// and adopt it under the name @p name. A source-backed grammar
	/// reloads from its texts, else from its files.
	bool adopt_grammar(const std::string& name, std::string text,
		source_map sources, bool from_source);
	/// Report "server path" and return false when paths are forbidden.
	bool paths_allowed();
	/// Data of the load command for a file: {"grammar", "loaded"}.
	tref load_file_data(const std::string& filename);
	/// Data of parse file and of load for a file, or nullptr when the
	/// path rule or a fixed grammar refuses it.
	tref parse_file_command(const std::string& filename);
	tref load_command(const std::string& filename);
	/// The result of the command @p nt with the data of @p body, in the
	/// timed scope of the command.
	cmd_result run_command(size_t nt, const std::function<tref()>& body);
	/// Warn and return false when the grammar is fixed.
	bool loads_allowed();
	/// The {"grammar", "loaded"} data of a load of @p name.
	tref load_answer(bool loaded,
		const std::string& name) const;

	tref state() const override;
	cmd_result run_statement(const trv& s) override;
	void on_parsed(tgf_repl_parser::result& r) override;
	void end_answer() override;
	void render_parse_tree(std::ostream& os) const override;

	/// A text print reads the parser tree, so the parse builds no JSON
	/// tree of its whole tree.
	bool tree_as_text_ = false;
	/// The shaped tree of the last parse with tree_as_text_, until its
	/// print.
	mutable htref text_tree_;
};

/// Specialized parser entry point (compiled-in grammar; no load/reload).
/// @p used_sources holds the texts of the used files by their logical names.
int tgf_specialized_run(int argc, char** argv,
	tgf_repl_evaluator::parser_type& parser,
	const char* display_name,
	const char* grammar_source,
	tgf_repl_evaluator::source_map used_sources = {});

/// An extra command of a session child. It sees each request before the
/// tgf commands and gives its answer, or nullptr to leave the request to
/// them.
using tgf_child_command = std::function<tref(tref request)>;

/// Run the JSON request loop on @p in until end of input or a quit
/// request. With @p init_stdin, one init line is read first and applied
/// before the first hello. @p extra is appended to the first hello report.
inline constexpr size_t tgf_json_max_line = repl_json_max_line;
int tgf_json_loop(tgf_repl_evaluator& re, std::istream& in,
	std::ostream& out, size_t max_line = tgf_json_max_line,
	bool init_stdin = false,
	diagnostics::report extra = diagnostics::report{},
	const tgf_child_command& child_command = {});

/// The {"grammar","start"} state object that every response carries.
tref state_value(const tgf_repl_evaluator& re);

/// The JSON form of an option value: a bool, a number, a string or an
/// array of strings.
tref build_option(const option_value& v);
/// The option value of the JSON @p v. Nothing for another kind, a
/// negative number, a fraction or a number over 2^53 or the largest size_t.
std::optional<option_value> option_of(tref v);

} // namespace idni

#endif // __IDNI__PARSER__TGF__TGF_CLI_H__
