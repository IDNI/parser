// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TGF_H__
#define __IDNI__PARSER__TGF_H__
#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "tgf_parser.generated.h"
#include "parser_strings.h"
#include "utility/devhelpers.h"
#include "utility/diagnostics.h"
#include "utility/escapes.h"
#include "utility/filesystem.h"
#include "utility/text_position.h"
#include "tgf_sources.h"

namespace idni {

template <typename C = char, typename T = C>
struct tgf {
	using tree     = tgf_parser::tree;
	using trv      = tree::traverser;
	using lit_t    = lit<C, T>;
	using prods_t  = prods<C, T>;
	using code     = idni::diagnostics::code;
	using result   = idni::diagnostics::result<grammar<C, T>>;
	using messages = idni::parser_strings::messages;
	using label    = idni::parser_strings::label;

	using sources         = tgf_sources<C>;
	using source_unit     = typename sources::source_unit;
	using source_map      = typename sources::source_map;
	using source_bundle   = typename sources::source_bundle;
	using source_resolver = typename sources::source_resolver;
	using file_resolver   = typename sources::file_resolver;
	using map_resolver    = typename sources::map_resolver;
	using load_context    = typename sources::load_context;

	static tgf_parser::parse_options load_parse_options(
		tgf_parser::parse_options po = {})
	{
		return sources::load_parse_options(po);
	}

	/// Parse TGF from the main text @p s and from the texts of its used
	/// files by their logical names, the paths from the folder of @p s. The
	/// load reads no file, and a used file with no text is an error.
	static result from_string(nonterminals<C, T>& nts_,
				  const std::basic_string<C>& s,
				  source_map sources, bool measure = false)
	{
		auto resolver = std::make_unique<map_resolver>();
		// a key takes the form of an identity of the resolver
		for (auto& [name, text] : sources)
			resolver->texts.emplace(fs::to_utf8(fs::lexically_normal(
				fs::to_path(name))), std::move(text));
		load_context ctx{ std::move(resolver) };
		return load(std::shared_ptr<nonterminals<C, T>>(
				std::shared_ptr<void>(), &nts_), ctx,
			ctx.add_view(s, {}, {}), measure);
	}
	/// Parse TGF from a string, creating and owning the symbol table.
	static result from_string(const std::basic_string<C>& s,
				  bool measure = false)
	{
		return from_string(std::shared_ptr<nonterminals<C, T>>{},
			s, measure);
	}
	/// Parse TGF from a string with a caller-provided symbol table.
	static result from_string(nonterminals<C, T>& nts_,
				  const std::basic_string<C>& s,
				  bool measure = false)
	{
		return from_string(
			std::shared_ptr<nonterminals<C, T>>(
				std::shared_ptr<void>(), &nts_), s, measure);
	}
	/// Parse TGF from a string with a shared symbol table. A null @p nts_
	/// makes the grammar create and own one.
	static result from_string(std::shared_ptr<nonterminals<C, T>> nts_,
				  const std::basic_string<C>& s,
				  bool measure = false)
	{
		load_context ctx{ std::make_unique<map_resolver>() };
		return load(std::move(nts_), ctx, ctx.add_view(s, {}, {}),
			measure);
	}
	/// Parse TGF from a file, creating and owning the symbol table.
	static result from_file(const std::string& filename,
				bool measure = false)
	{
		return from_file(std::shared_ptr<nonterminals<C, T>>{},
			filename, measure);
	}
	/// Parse TGF from a file with a caller-provided symbol table.
	static result from_file(nonterminals<C, T>& nts_,
				const std::string& filename,
				bool measure = false, source_bundle* loaded = nullptr)
	{
		return from_file(
			std::shared_ptr<nonterminals<C, T>>(
				std::shared_ptr<void>(), &nts_), filename, measure,
			loaded);
	}
	/// Parse TGF from a file with a shared symbol table. A null @p nts_
	/// makes the grammar create and own one. @p loaded gets the texts that
	/// the load read, so a later load from them reads no file.
	static result from_file(std::shared_ptr<nonterminals<C, T>> nts_,
				const std::string& filename,
				bool measure = false, source_bundle* loaded = nullptr)
	{
		load_context ctx{ std::make_unique<file_resolver>() };
		result R;
		auto root = ctx.add_root_file(filename, R.report());
		if (!root) return R;
		auto r = load(std::move(nts_), ctx, *root, measure);
		if (loaded) *loaded = ctx.bundle();
		return r;
	}

	/// Parse TGF from a string but split it to statements first
	static result from_string_presplit(
		nonterminals<C, T>& nts_,
		const std::basic_string<C>& s,
		tgf_parser::parse_options po = {})
	{
		load_context ctx{ std::make_unique<map_resolver>() };
		return load_presplit(nts_, ctx, ctx.add_view(s, {}, {}), po);
	}
	/// Parse TGF from a file but split it to statements first
	static result from_file_presplit(
		nonterminals<C, T>& nts_,
		const std::string& filename,
		tgf_parser::parse_options po = {})
	{
		load_context ctx{ std::make_unique<file_resolver>() };
		result R;
		auto root = ctx.add_root_file(filename, R.report());
		if (!root) return R;
		return load_presplit(nts_, ctx, *root, po);
	}
	/// The texts of the file @p filename and of its used files, read with the
	/// rules of from_file() and with no grammar build.
	static idni::diagnostics::result<source_bundle> collect_file(
		const std::string& filename)
	{
		return sources::collect_file(filename);
	}

private:
	static result load(std::shared_ptr<nonterminals<C, T>> nts_,
		load_context& ctx, const source_unit& unit, bool measure)
	{
		if (!nts_) nts_ = std::make_shared<nonterminals<C, T>>();
		auto& p = tgf_parser::instance();
		const auto po = load_parse_options({
			.start = tgf_parser::start,
			.measure_scopes = measure,
			.measure_counters = measure,
			// the error of a text of a file names its file below
			.report_syntax_error = unit.name.empty()
		});
		const auto s = unit.text;

		result R;
		{
			auto _ = R.open_if(measure, label::grammar_load);
			std::optional<typename tgf_parser::result> pr;
			tref n;
			{
				auto _p = R.open_if(measure, label::tgf_parse);
				pr.emplace(p.parse(s.data(), s.size(), po));
				if (!pr->found) {
					if (!pr->report().empty())
						R.append(std::move(pr->report()));
					if (!unit.name.empty()) report_parse_error<
						char, char32_t>(R.report(),
						pr->parse_error, po.error_verbosity,
						unit.name);
					return R;
				}
				n = pr->get_shaped_tree2();
				if (!pr->report().empty())
					R.append(std::move(pr->report()));
			}
			{
				auto _b = R.open_if(measure, label::tgf_build);
				grammar_builder b(std::move(nts_));
				b.ctx_ = &ctx;
				b.unit_ = b.root_unit_ = &unit;
				// build() / predefined_char_classes() take a raw
				// report*, so errors written there do NOT trigger
				// the result<> value-drop invariant. Gate emplace
				// on has_error() — this is the canonical pattern;
				// see the comment on predefined_char_classes in
				// src/grammar.tmpl.h.
				b.build(trv(n), &R.report(), pr->get_terminals());
				if (!R.report().has_error()) {
					// a directive name the grammar lacks fails the load
					auto gr = b.g();
					if (!R.report().has_error())
						R.emplace(std::move(gr));
				}
			}
		}
		return R;
	}

	static result load_presplit(nonterminals<C, T>& nts_,
		load_context& ctx, const source_unit& unit,
		tgf_parser::parse_options po)
	{
		result R;
		R.report().reset(label::grammar_load);
		grammar_builder b(nts_);
		b.ctx_ = &ctx;
		b.root_unit_ = &unit;
		b.presplit_ = true;
		const bool parsed = b.build_presplit(unit, R, po);
		// a statement with a semantic error, a bad range for example,
		// fails the load as a parse error does
		if (!parsed || R.report().has_error()) return R;
		auto gr = b.g();
		if (!R.report().has_error()) R.emplace(std::move(gr));
		return R;
	}

	using import_walk = typename sources::import_walk;

	struct grammar_builder : import_walk {
		using import_walk::diag, import_walk::source_, import_walk::unit_,
			import_walk::ctx_, import_walk::chain_, import_walk::done_,
			import_walk::line_base_, import_walk::col_base_,
			import_walk::report_at, import_walk::position,
			import_walk::span_text, import_walk::dir_arg_text,
			import_walk::report_decode,
			import_walk::dir_name, import_walk::dynamic_cmd_words,
			import_walk::dynamic_value, import_walk::is_file_use,
			import_walk::file_use_form, import_walk::open_import,
			import_walk::expand, import_walk::scopes_,
			import_walk::with_entries_, import_walk::new_scope,
			import_walk::done_key, import_walk::scoped_name,
			import_walk::report_unused_with, import_walk::again_;
		using typename import_walk::escape_state, typename import_walk::part;
		using label    = idni::parser_strings::label;
		using messages = idni::parser_strings::messages;
		prods_t ps, nul{ lit_t{} };
		nonterminals<C, T>& nts;
		std::shared_ptr<nonterminals<C, T>> nts_handle;
		/// char class names coming from @use char class ..., in the order
		/// of the file, so that the class nonterminals keep their ids
		std::vector<std::string> cc_names{};
		/// the names of the __E_icase_ rules of the grammar
		std::set<std::string> icase_rules_{};
		/// @use char class <class> as <name>, by the class
		std::map<std::string, std::string> cc_renames{};
		/// every <class> as <name> of @use, in the order of the file
		std::vector<std::pair<std::string, std::string>> cc_aliases{};
		/// the count of cc_aliases that collect_cc_renames read. A presplit
		/// load calls it for each statement, so each alias counts once.
		size_t cc_aliases_read_ = 0;
		/// a renamed class listed again, which has its load error
		std::set<std::string> cc_again{};
		/// plain (non-glob) @highlight pattern names seen so far.
		std::set<std::string> highlight_plain_names{};
		/// @dynamic names seen so far, which have no production yet
		std::set<std::string> dynamic_names{};
		/// the head rule of @highlight variant, checked after the rules
		std::string highlight_variant_head{};
		/// The name of the first @variants profile of the file.
		std::string first_variant{};
		/// The line and the column of each @api target, for the checks
		/// of g()
		std::map<std::string, std::pair<size_t, size_t>> api_places_{};
		/// The directives of this load, so a load never writes into the
		/// repository of the thread.
		idni::options_repository own_;
		char_class_fns<T> cc;
		/// only the @start, @variant and default profile of the root act
		const source_unit* root_unit_ = nullptr;
		/// a presplit load builds each statement alone, so a used file
		/// loads at its directive
		bool presplit_ = false;
		bool stop_ = false;
		idni::diagnostics::result<grammar<C, T>>* res_ = nullptr;
		tgf_parser::parse_options po_{};
		struct piece { size_t part; trv statement; };
		// the char-classes entries of the ranges, which g() adds at once
		std::vector<std::string> range_entries_;
		/// A group has a generated head, so the message names the rule of
		/// the text that holds it.
		struct negation_only_place {
			std::string head, rule; size_t line, col;
			const source_unit* unit;
		};
		std::vector<negation_only_place> negation_only_places_{};
		/// The production or the shorthand rule that the load reads.
		std::string rule_{};
		using element = rule_element<C, T>;
		using form = typename element::form;
		/// The rule descriptions, null unless describe-rules is true
		std::shared_ptr<rule_descriptions<C, T>> descs_{};
		/// An open list of alternatives. A muted frame takes no element,
		/// so a later conjunct of a conjunction does not show.
		struct rec_frame {
			std::vector<rule_alternative<C, T>>* alts = nullptr;
			std::string guard = {};
			size_t cur = 0;
			bool mute = false;
		};
		std::vector<rec_frame> frames_{};
		/// The element of the last term or factor
		std::optional<element> last_{};
		/// The @escape profile of the terminals, by its name
		std::string escape_name_ = "tgf";
		idni::escapes::profile string_profile_ = idni::escapes::tgf_string;
		idni::escapes::profile char_profile_ = idni::escapes::tgf_char;
		/// A presplit load reads each @escape before its first statement.
		bool escape_prescanned_ = false;
		/// the scope of the names of the active text
		size_t scope_ = 0;
		/// The scope and the with entry that gave each rule head
		std::map<std::string, typename import_walk::name_origin>
			head_origin_{};
		/// The classes of each @use char class of a presplit load, so a
		/// body name of a prefixed file does not depend on their order
		std::set<std::string> prescanned_classes_{};
		/// One @use "PATH" of a file: the identity of the used file, its
		/// prefix and its with list
		struct file_use {
			std::string identity, prefix;
			std::map<std::string, std::string> with{};
		};
		/// The rule heads and the labels of one file, and its uses
		struct file_names {
			std::set<std::string> heads{};
			std::vector<file_use> uses{};
		};
		/// The names of each file of the load, by its identity, read from
		/// its trees before the build
		std::map<std::string, file_names> file_names_{};
		/// The name in the grammar of each rule head and each label of
		/// the load, read before the build
		std::set<std::string> load_heads_{};
		bool load_heads_read_ = false;
		/// The names of the heads of each file and of the files that it
		/// uses, in the names of that file, by its identity
		std::map<std::string, std::set<std::string>> copy_names_{};
		struct statement {
			const char* text; size_t size, line, col, offset;
		};
		/// One statement of a presplit load, parsed one time by the prescan
		struct parsed_statement {
			size_t line = 0, col = 0, offset = 0;
			bool found = false;
			typename parser<char, char32_t>::error error{};
			idni::diagnostics::report report{};
			htref keep{};
			std::u32string points{};
		};
		/// The parsed statements of each file of a presplit load, by its
		/// identity. A file with two prefixes builds its statements twice.
		std::map<std::string, std::vector<parsed_statement>> parsed_{};
		/// the identity of each file that the prescan parsed
		std::set<std::string> prescanned_{};
		grammar_builder(nonterminals<C, T>& nts_)
			: nts(nts_),
			  nts_handle(std::shared_ptr<nonterminals<C, T>>(
				std::shared_ptr<void>(), &nts_)) {}
		grammar_builder(std::shared_ptr<nonterminals<C, T>> nts_)
			: nts(*nts_), nts_handle(std::move(nts_)) {}
		void build(const trv& t,
			idni::diagnostics::report* rep = nullptr,
			std::u32string source_text = {}) {
			diag = rep;
			// the parts end with this call, so their code points do too
			struct restore {
				std::u32string_view& v, old;
				~restore() { v = old; }
			} keep_source{ source_, source_ };
			std::deque<part> parts;
			parts.push_back({ unit_, t, std::move(source_text),
				escape(), {}, scope_ });
			std::vector<piece> pieces;
			if (ctx_ && !presplit_) {
				chain_ = { { unit_ } };
				expand(parts, 0, [&pieces](size_t at, const trv& st) {
					pieces.push_back({ at, st });
				}, [this](const part& p) { activate(p); });
				if (diag && diag->has_error()) return;
				for (const auto& p : parts) {
					auto [it, fresh] = file_names_.try_emplace(
						p.unit->identity);
					if (!fresh) continue;
					activate(p);
					read_names(it->second, p.tree);
				}
				check_use_again();
				if (diag && diag->has_error()) return;
				read_load_heads(parts.front().unit->identity);
			} else for (const auto& st : (t || tgf_parser::statement)())
				pieces.push_back({ 0, st });
			if (!descs_ && idni::options().find("describe-rules")
				&& idni::options().get<bool>("describe-rules"))
					descs_ = std::make_shared<rule_descriptions<C, T>>();
			// each directive writes its option into own_ at once, and the
			// bind in g() pushes the values into the grammar
			keep(own_.declare(grammar_option_set()));
			auto each_directive = [&](auto&& f) {
				for (const auto& pc : pieces)
				for (const auto& d : (pc.statement
					|| tgf_parser::directive)())
				{
					activate(parts[pc.part]);
					f(d);
					parts[pc.part].escape = escape();
				}
			};
			each_directive([this](const trv& d) { collect_cc_names(d); });
			collect_cc_renames();
			cc = predefined_char_classes<C, T>(cc_names, cc_renames,
				nts, diag);
			std::vector<std::string> cc_entries;
			for (const auto& cc_name : cc_names)
				if (auto it = cc_renames.find(cc_name);
					it != cc_renames.end())
						cc_entries.push_back(cc_name + std::string(
							detail::char_class_as) + it->second);
				else cc_entries.push_back(cc_name);
			if (!cc_entries.empty())
				edit_list("char-classes", cc_entries);
			each_directive([this](const trv& d) { directive(d); });
			// the first profile is the default when no @variant selects one
			if (!first_variant.empty()
				&& own_.get<std::string>("variant").empty())
					set_option("variant", first_variant);
			for (const auto& pc : pieces)
			for (const auto& pr : (pc.statement
				|| tgf_parser::production)())
			{
				activate(parts[pc.part]);
				production(pr);
			}
			activate(parts[0]);
			if (!presplit_) report_unused_with(0);
			if (!diag) return;
			std::set<size_t> defined, referenced;
			for (const auto& p : ps) {
				if (p.first.nt()) defined.insert(p.first.n());
				for (const auto& cj : p.second)
				for (const auto& lt : cj)
				for (const auto& l : lt)
					if (l.nt()) referenced.insert(l.n());
			}
			// a renamed class has only its new name in this grammar
			std::set<std::string> old_names, cc_locals(cc_again);
			for (const auto& cc_name : cc_names)
				if (!cc_renames.count(cc_name)) cc_locals.insert(cc_name);
				else if (!cc_again.count(cc_name))
					old_names.insert(cc_name);
			for (const auto& [cc_name, local] : cc_aliases)
				cc_locals.insert(local);
			const bool unproductive_error =
				idni::options().find("unproductive-error")
				&& idni::options().get<bool>("unproductive-error");
			auto report_unproductive = [&](const std::string& name) {
				// a @use name that is no class got its load error
				if (cc_locals.count(name)) return;
				// a @dynamic nonterminal has no alternatives yet
				if (dynamic_names.count(name)) return;
				if (unproductive_error) diag->error(code::invalid_argument,
					messages::unproductive_nonterminal,
					{{ label::name, name }});
				else diag->warning(
					messages::unproductive_nonterminal,
					{{ label::name, name }});
			};
			for (auto nt : referenced) {
				if (defined.count(nt)) continue;
				if (cc.is_fn(nt)) continue;
				auto name = nts.get(nt);
				if (old_names.count(name)) {
					diag->error(
						idni::diagnostics::code::invalid_argument,
						messages::char_class_old_name,
						{{ label::name, name }});
					continue;
				}
				if (name.size() >= 2 && name[0] == '_'
					&& name[1] == '_') continue;
				report_unproductive(name);
			}
			std::set<std::string> defined_names;
			for (auto nt : defined) defined_names.insert(nts.get(nt));
			for (auto& name : highlight_plain_names)
				if (!defined_names.count(name)) report_unproductive(name);
		}
		/// Parse the statement @p st with the options of the load. The
		/// build reports its error.
		parsed_statement parse_statement(const statement& st) {
			auto po = po_;
			po.start = tgf_parser::start_statement;
			po = load_parse_options(po);
			auto r = tgf_parser::instance().parse(st.text, st.size, po);
			parsed_statement k{ .line = st.line, .col = st.col,
				.offset = st.offset, .found = r.found };
			if (!r.found) k.error = r.parse_error;
			else k.keep = tree::geth(r.get_shaped_tree2());
			k.report = std::move(r.report());
			if (r.found) k.points = r.get_terminals();
			return k;
		}
		/// Build the statement @p k, or report its parse error. A file with
		/// two prefixes builds it twice, so @p k stays as it is.
		int build_parsed(const parsed_statement& k,
			idni::diagnostics::result<grammar<C, T>>& res)
		{
			if (!k.found) {
				auto err = k.error;
				// an input limit error has no syntax context, and the
				// report of the parse already holds it
				if (err.ctxt.empty() && k.report.has_error()) {
					res.append(idni::diagnostics::report(k.report));
					return 1;
				}
				if (err.line == 1) err.col += k.col;
				auto msg = err.to_str(po_.error_verbosity, k.line);
				diag = &res.report();
				if (err.invalid_input) report_at(unit_, true,
					code::invalid_utf8, msg, k.line + err.line, err.col,
					{ label::loc, err.loc },
					idni::diagnostics::attr_in{ label::byte,
						k.offset + err.input_pos });
				else report_at(unit_, true, code::parse_error, msg,
					k.line + err.line, err.col,
					{ label::loc, err.loc });
				return 1;
			}
			line_base_ = k.line, col_base_ = k.col;
			if (!k.report.empty())
				res.append(idni::diagnostics::report(k.report));
			build(trv(k.keep->get()), &res.report(), k.points);
			line_base_ = 0, col_base_ = 0;
			return 0;
		}
		/// Apply each @escape of the statements @p kept, and nothing else.
		/// A statement that does not parse gets its error in the build.
		void prescan_escape(const std::vector<parsed_statement>& kept,
			idni::diagnostics::result<grammar<C, T>>& res)
		{
			diag = &res.report();
			for (const auto& k : kept) {
				if (!k.found) continue;
				source_ = k.points;
				trv t(k.keep->get());
				auto directives = (t || tgf_parser::statement)
					|| tgf_parser::directive;
				for (const auto& d : directives())
					if (dir_name(d) == "escape") escape_dir(d);
			}
			source_ = {};
		}
		grammar<C, T> g() {
			// a presplit load of no statement never runs build()
			keep(own_.declare(grammar_option_set()));
			if (!range_entries_.empty())
				edit_list("char-classes", range_entries_);
			check_highlight_variant_head();
			grammar<C, T> gr(nts_handle, ps,
				prods_t(nts(own_.get<std::string>("start"))), cc, {},
				diag);
			check_api_targets(gr);
			if (descs_) gr.set_descriptions(descs_);
			// the bind pushes the directives through the codec, which
			// reports a name the grammar does not have
			{
				idni::options_scope scope(own_);
				keep(gr.bind_options());
				gr.unbind_options();
			}
			for (const auto& [target, at] : api_places_)
				if (const auto id = nts.find(from_str<C>(target)))
					gr.set_api_place(*id, at.first, at.second);
			// @enable and @variant rebuild the grammar after its load
			keep(gr.check_lookaheads());
			keep(gr.check_regular());
			check_negation_only(gr);
			return gr;
		}
		/// A presplit load builds each statement alone, so only g() sees
		/// all the rules.
		void check_highlight_variant_head() {
			if (highlight_variant_head.empty()) return;
			for (const auto& p : ps)
				if (p.first.nt() && nts.get(p.first.n())
					== highlight_variant_head) return;
			if (diag) diag->warning(
				messages::unknown_highlight_variant_rule,
				{{ label::name, highlight_variant_head }});
			highlight_variant_head.clear();
			set_option("highlight-variant", option_list{});
		}
		/// A presplit load builds each statement alone, so only g() sees
		/// all the rules. A bad target goes out of the option, so the bind
		/// does not report it again.
		void check_api_targets(const grammar<C, T>& gr) {
			if (api_places_.empty()) return;
			option_list kept;
			for (const auto& entry : own_.get<option_list>("api")) {
				const std::string target = idni::detail::option_trim(
					std::string_view(entry).substr(0,
						idni::detail::api_entry_colon(entry)));
				const auto id = nts.find(from_str<C>(target));
				if (id && gr.api_target(*id, dynamic_names)) {
					kept.push_back(entry);
					continue;
				}
				const auto [line, col] = api_places_[target];
				if (diag) diag->error(code::invalid_argument,
					messages::api_unknown_target, {
					{ label::target, target },
					{ label::line, line }, { label::col, col } });
			}
			set_option("api", std::move(kept));
		}
		/// A start with negations only accepts each input that no negation
		/// matches. Below the start, also as a use of the start in a body,
		/// such a production has no span to check.
		void check_negation_only(const grammar<C, T>& gr) {
			if (!diag) return;
			const lit_t start = gr.start_literal();
			const std::string name_of_start = start.to_std_string();
			const bool start_valid = !start.nt()
				|| !gr.negation_only_errors(start).contains(start.n());
			for (const auto& [head, rule, line, col, u]
				: negation_only_places_)
				if (head == name_of_start && start_valid)
					report_at(u, false, code::warning,
						messages::negation_only, line, col,
						{ label::name, rule });
				else report_at(u, true, code::invalid_argument,
					messages::negation_only_below_start, line, col,
					{ label::name, rule });
		}
		escape_state escape() const {
			return { escape_name_, string_profile_, char_profile_ };
		}
		void set_escape(const escape_state& e) {
			escape_name_ = e.name;
			string_profile_ = e.string_profile;
			char_profile_ = e.char_profile;
		}
		/// The text, the file and the escape profile of @p p act.
		void activate(const part& p) {
			unit_ = p.unit;
			scope_ = p.scope;
			source_ = p.points;
			set_escape(p.escape);
		}
		bool is_root() const { return unit_ == root_unit_; }
		/// Split @p unit into statements and build each one with the escape
		/// profile of the unit. False after a syntax error.
		bool build_presplit(const source_unit& unit,
			idni::diagnostics::result<grammar<C, T>>& R,
			tgf_parser::parse_options po)
		{
			res_ = &R, po_ = po, unit_ = &unit;
			if (chain_.empty()) chain_ = { { &unit } };
			prescan(unit);
			read_load_heads(unit.identity);
			unit_ = &unit;
			set_escape({ "tgf", idni::escapes::tgf_string,
				idni::escapes::tgf_char });
			const auto& statements = parsed_[unit.identity];
			// the whole file has one escape profile, also before its @escape
			prescan_escape(statements, R);
			escape_prescanned_ = true;
			for (const auto& st : statements)
				if (build_parsed(st, R) == 1 || stop_)
					return !(stop_ = true);
			return true;
		}
		/// Parse each statement of @p u and of the files that it uses one
		/// time. The classes and the rule names come first, so a body name
		/// does not depend on the order. The build reports the errors.
		void prescan(const source_unit& u) {
			if (!prescanned_.insert(u.identity).second) return;
			const auto saved_diag = diag;
			diag = nullptr;
			auto& kept = parsed_[u.identity];
			auto& names = file_names_[u.identity];
			for (const auto& st : split_statements(u)) {
				const auto& k = kept.emplace_back(parse_statement(st));
				if (!k.found) continue;
				const trv t(k.keep->get());
				unit_ = &u, source_ = k.points;
				read_names(names, t);
				for (const auto& d : ((t || tgf_parser::statement)
					|| tgf_parser::directive)())
				{
					unit_ = &u, source_ = k.points;
					if (!is_file_use(d)) {
						std::vector<std::pair<std::string,
							std::string>> aliases;
						for (auto& n : char_class_use(d, aliases))
							prescanned_classes_.insert(std::move(n));
						for (auto& [cc_name, local] : aliases)
							prescanned_classes_.insert(local);
						continue;
					}
					auto form = file_use_form(d);
					if (!form) continue;
					auto id = ctx_->resolver->identity(form->path, &u);
					if (!id.has_value()
						|| prescanned_.count(id.value())) continue;
					auto text = ctx_->read(id.value());
					if (!text.has_value()) continue;
					source_unit used;
					used.owned = std::move(text).value();
					used.text = used.owned;
					used.identity = id.value();
					used.starts = line_starts([&used](size_t i) {
						return used.text[i]; }, used.text.size());
					prescan(used);
					ctx_->read_ahead.emplace(used.identity,
						std::move(used.owned));
				}
			}
			source_ = {};
			diag = saved_diag;
		}
		/// The statements of @p unit, each with its dot. The text after
		/// the last dot is no statement.
		static std::vector<statement> split_statements(
			const source_unit& unit)
		{
			auto c = unit.text.data();
			size_t last = 0;
			auto l = unit.text.size();
			bool in_string = false;
			bool in_comment = false;
			bool in_char = false;
			bool in_escape = false;
			std::vector<statement> statements;

			auto escape = [&in_escape](char c) {
				bool ret = in_escape;
				if (in_escape) in_escape = false;
				if (ret) return ret;
				return in_escape = (c == '\\');
			};
			for (size_t i = 0; i != l; ++i) {
				if (in_comment) {
					if (c[i] == '\n') in_comment = false;
				}
				else if (in_string) {
					if (escape(c[i])) continue;
					if (c[i] == '"') in_string = false;
				}
				else if (in_char) {
					if (escape(c[i])) continue;
					if (c[i] == '\'') in_char = false;
				}
				else if (c[i] == '\'') in_char = true;
				else if (c[i] == '"') in_string = true;
				else if (c[i] == '#') in_comment = true;
				// the dots of a range never end a statement
				else if (c[i] == '.' && i + 1 != l && c[i + 1] == '.')
					++i;
				else if (c[i] == '.') {
					const char* nc = c + last;
					size_t nl = i - last + 1;
					const text_position at =
						position_in(unit.starts, last);
					// a statement can start inside a line, after
					// another one
					size_t col_start = 0;
					for (size_t j = at.line_start; j != last; ++j)
						if ((c[j] & 0xC0) != 0x80) ++col_start;
					last = i + 1;
					statements.push_back({ nc, nl, at.line - 1,
						col_start, static_cast<size_t>(nc - c) });
				}
			}
			return statements;
		}
		/// Load the used file @p path of a presplit load at its directive
		/// @p d, and restore the state of the file of the directive.
		void import_presplit(typename import_walk::use_form form,
			const trv& d)
		{
			auto [line, col] = position(d);
			const std::string path = form.path;
			const size_t sc = new_scope(scope_, std::move(form), line,
				col);
			const source_unit* u = open_import(path, d, sc);
			if (!u) {
				check_use_again();
				return;
			}
			const auto saved_unit = unit_;
			const auto saved_source = source_;
			const auto saved_escape = escape();
			const size_t saved_line = line_base_, saved_col = col_base_;
			const size_t saved_scope = scope_;
			chain_.back().line = line;
			chain_.back().col = col;
			chain_.push_back({ u });
			scopes_[sc].loaded = true;
			scope_ = sc;
			build_presplit(*u, *res_, po_);
			chain_.pop_back();
			if (!stop_) {
				done_.insert(done_key(u, sc));
				report_unused_with(sc);
			}
			unit_ = saved_unit, source_ = saved_source;
			scope_ = saved_scope;
			set_escape(saved_escape);
			line_base_ = saved_line, col_base_ = saved_col;
		}
		/// Merge @p r into diag. True when it has no error.
		bool keep(idni::diagnostics::result<void> r) {
			const bool ok = !r.has_error();
			if (diag) diag->append(std::move(r).report());
			return ok;
		}
		void set_option(std::string_view name, option_value v) {
			keep(own_.set(name, std::move(v)));
		}
		/// Add @p names to the list option @p name, or remove them.
		void edit_list(std::string_view name,
			const std::vector<std::string>& names, bool add = true)
		{
			if (!own_.find(name)) return;
			auto list = own_.get<option_list>(name);
			for (const auto& n : names) {
				std::erase(list, n);
				if (add) list.push_back(n);
			}
			set_option(name, std::move(list));
		}
	private:
		size_t id = 0;
		size_t node2nt(const trv& t) {
			return nts.get(dir_arg_text(t));
		}
		/// Each file shares the char classes, so a class keeps its name.
		bool is_class_name(const std::string& n) const {
			if (std::ranges::find(cc_names, n) != cc_names.end()
				|| prescanned_classes_.contains(n)) return true;
			for (const auto& [cc_name, local] : cc_aliases)
				if (local == n) return true;
			return false;
		}
		/// The name in the grammar of the rule @p n of the active text
		std::string rule_name(const std::string& n) {
			if (scope_ == 0 || n.find('*') != std::string::npos) return n;
			std::string r = scoped_name(scope_, n, false);
			return is_class_name(n) && !load_heads_.contains(r) ? n : r;
		}
		/// Fill load_heads_ from the names of the files of the load with
		/// the root file @p root, one time
		void read_load_heads(const std::string& root) {
			if (load_heads_read_) return;
			load_heads_read_ = true;
			std::vector<const file_use*> steps;
			std::vector<std::string> way;
			std::set<std::string> done;
			read_load_heads(root, steps, way, done);
		}
		/// Add the name in the grammar of each head of the file @p id and
		/// of the files that it uses. @p steps holds the prefixed uses from
		/// the root, the innermost last, as the scopes of scoped_name do.
		void read_load_heads(const std::string& id,
			std::vector<const file_use*>& steps,
			std::vector<std::string>& way, std::set<std::string>& done)
		{
			auto f = file_names_.find(id);
			if (f == file_names_.end()
				|| std::ranges::find(way, id) != way.end()) return;
			std::string key = id + '\n';
			for (const auto* s : steps) key += s->prefix + "::";
			if (!done.insert(std::move(key)).second) return;
			for (std::string n : f->second.heads) {
				for (auto s = steps.rbegin(); s != steps.rend(); ++s) {
					auto w = (*s)->with.find(n);
					n = w != (*s)->with.end() ? w->second
						: (*s)->prefix + "::" + n;
				}
				load_heads_.insert(std::move(n));
			}
			way.push_back(id);
			for (const auto& u : f->second.uses) {
				if (!u.prefix.empty()) steps.push_back(&u);
				read_load_heads(u.identity, steps, way, done);
				if (!u.prefix.empty()) steps.pop_back();
			}
			way.pop_back();
		}
		/// The heads and the labels of the file @p id and of the files that
		/// it uses, each with the name that it has in the file @p id
		const std::set<std::string>& copy_names(const std::string& id) {
			if (auto it = copy_names_.find(id); it != copy_names_.end())
				return it->second;
			// the empty entry stops a cycle, which the build reports
			auto& r = copy_names_[id];
			auto f = file_names_.find(id);
			if (f == file_names_.end()) return r;
			std::set<std::string> names = f->second.heads;
			for (const auto& u : f->second.uses)
				for (std::string n : copy_names(u.identity)) {
					if (!u.prefix.empty()) {
						auto w = u.with.find(n);
						n = w != u.with.end() ? w->second
							: u.prefix + "::" + n;
					}
					names.insert(std::move(n));
				}
			return r = std::move(names);
		}
		/// Report each second use of a copy that gives a rule of the copy
		/// another name than the first use, through the with list of an
		/// outer use. The second use loads nothing, so the name is lost.
		void check_use_again() {
			for (const auto& a : again_)
				for (const auto& n : copy_names(a.identity))
					if (scoped_name(a.first, n, false)
						!= scoped_name(a.scope, n, false))
					{
						report_at(a.unit, true, code::invalid_argument,
							messages::use_with_again, a.line, a.col,
							{ label::name, a.path });
						break;
					}
			again_.clear();
		}
		/// Add the rule heads, the labels and the uses of the statements of
		/// @p t to @p f. The build reports the errors of the statements.
		void read_names(file_names& f, const trv& t) {
			const auto saved_diag = diag;
			diag = nullptr;
			for (const auto& st : (t || tgf_parser::statement)()) {
				for (const auto& pr : (st || tgf_parser::production)()) {
					f.heads.insert(dir_arg_text(pr | tgf_parser::sym));
					read_labels(f, pr);
				}
				for (const auto& d : (st || tgf_parser::directive)()) {
					if (!is_file_use(d)) continue;
					auto form = file_use_form(d);
					if (!form) continue;
					auto id = ctx_->resolver->identity(form->path, unit_);
					if (!id.has_value()) continue;
					file_use u{ id.value(), form->prefix };
					for (const auto& e : form->with)
						u.with.emplace(e.from, e.to);
					f.uses.push_back(std::move(u));
				}
			}
			diag = saved_diag;
		}
		/// Add the name of each label below @p t to @p f
		void read_labels(file_names& f, const trv& t) {
			for (const auto& c : (t | trv::children)()) {
				if ((c | trv::nonterminal) == tgf_parser::shorthand_rule)
					f.heads.insert(dir_arg_text(c | tgf_parser::sym));
				read_labels(f, c);
			}
		}
		std::vector<std::string> rule_names(std::vector<std::string> v) {
			for (auto& n : v) n = rule_name(n);
			return v;
		}
		/// The name in the grammar of the rule head or the label @p n at
		/// @p at, or nullopt after an error
		std::optional<std::string> head_name(const std::string& n,
			const trv& at)
		{
			if (n.find("::") != std::string::npos) {
				if (diag) {
					auto [line, col] = position(at);
					report_at(unit_, true, code::invalid_argument,
						messages::rule_head_prefix, line, col,
						{ label::name, n });
				}
				return std::nullopt;
			}
			typename import_walk::name_origin origin{};
			const std::string r = scope_ == 0 ? n
				: scoped_name(scope_, n, true, &origin);
			auto [it, fresh] = head_origin_.emplace(r, origin);
			if (fresh || it->second == origin) return r;
			// a name of a with list or of a prefix joins no other rule. A
			// later scope is no parent, so its entry took the name.
			const auto& was = it->second;
			if (const size_t at = origin.second && (!was.second
				|| origin.first >= was.first) ? origin.second : was.second)
			{
				auto& e = with_entries_[at - 1];
				if (diag && !e.reported) {
					e.reported = true;
					report_at(e.unit, true, code::invalid_argument,
						messages::use_with_name_taken, e.line, e.col,
						{ label::name, e.to });
				}
				return r;
			}
			auto& sc = scopes_[origin.first ? origin.first : was.first];
			if (diag && !sc.reported) {
				sc.reported = true;
				report_at(sc.unit, true, code::invalid_argument,
					messages::use_prefix_name_taken, sc.line, sc.col,
					{ label::name, r });
			}
			return r;
		}
		/// True when name is a token type of the @highlight legend.
		static bool is_highlight_token_type(const std::string& name) {
			for (auto& t : highlight_token_types)
				if (t == name) return true;
			return false;
		}
	// ---- directive helpers (relaxed grammar) ----




	// Collect all sym args from cmd blocks and dir_pairs.
	/// An alias of a dir_list gives its class and goes to \p aliases, or
	/// is skipped without it.
	std::vector<std::string> dir_sym_args(const trv& t,
		std::vector<std::pair<std::string, std::string>>* aliases
			= nullptr)
	{
		std::vector<std::string> v;
		// from directive_cmd blocks
		for (auto& cmd : (t || tgf_parser::directive_cmd)())
		for (auto& s : (cmd || tgf_parser::sym)())
			v.push_back(dir_arg_text(s));
		// from dir_pair blocks
		for (auto& p : (t || tgf_parser::dir_pair)())
		for (auto& lst : (p || tgf_parser::dir_list)())
		for (auto& c : (lst | trv::children)())
		{
			auto txt = c | trv::terminals;
			if (txt == "," || txt == ";") continue;
			if ((c | trv::nonterminal)
				!= tgf_parser::dir_arg) continue;
			auto a = c | trv::only_child;
			if ((a | trv::nonterminal) == tgf_parser::dir_alias) {
				auto syms = (a || tgf_parser::dir_sym)();
				if (!aliases || syms.size() != 2) continue;
				aliases->emplace_back(dir_arg_text(syms[0]),
					dir_arg_text(syms[1]));
				v.push_back(aliases->back().first);
				continue;
			}
			txt = dir_arg_text(a);
			if (!txt.empty()) v.push_back(txt);
		}
		return v;
	}


	// ---- directive processing ----

	void collect_cc_names(const trv& t) {
		std::vector<std::pair<std::string, std::string>> aliases;
		for (auto& n : char_class_use(t, aliases))
			cc_names.push_back(std::move(n));
		cc_aliases.insert(cc_aliases.end(), aliases.begin(), aliases.end());
	}

	/// The classes of the directive @use char class @p t, and each
	/// <class> as <name> of it in @p aliases. None for another directive.
	std::vector<std::string> char_class_use(const trv& t,
		std::vector<std::pair<std::string, std::string>>& aliases)
	{
		std::vector<std::string> names;
		if (dir_name(t) != "use") return names;
		std::vector<std::pair<std::string, std::string>> found;
		auto args = dir_sym_args(t, &found);
		// find "char class" or "char classes" and collect everything after
		for (size_t i = 0; i + 1 < args.size(); ++i)
			if (args[i] == "char"
				&& (args[i+1] == "class"
					|| args[i+1] == "classes"))
			{
				for (size_t j = i + 2;
					j < args.size(); ++j)
					if (!args[j].empty())
					    names.push_back(args[j]);
				aliases = std::move(found);
				return names;
			}
		return names;
	}

	// A class renamed two times, or listed beside its rename, is an error.
	// The class stays once in cc_names, at its first place.
	void collect_cc_renames() {
		const std::set<std::string> reported = cc_again;
		for (; cc_aliases_read_ != cc_aliases.size(); ++cc_aliases_read_) {
			const auto& [cc_name, local] = cc_aliases[cc_aliases_read_];
			if (!cc_renames.emplace(cc_name, local).second)
				cc_again.insert(cc_name);
		}
		std::set<std::string> seen;
		std::vector<std::string> names;
		for (const auto& cc_name : cc_names) {
			if (!cc_renames.count(cc_name)) names.push_back(cc_name);
			else if (seen.insert(cc_name).second)
				names.push_back(cc_name);
			else cc_again.insert(cc_name);
		}
		cc_names = std::move(names);
		for (const auto& cc_name : cc_again)
			if (reported.contains(cc_name)) continue;
			else if (diag) diag->error(
				idni::diagnostics::code::invalid_argument,
				messages::char_class_listed_again,
				{{ label::name, cc_name }});
			else std::cerr << messages::char_class_listed_again
				<< ": " << cc_name << '\n';
	}

	void directive(const trv& t) {
		std::string name = dir_name(t);
		if (name.empty() || name.size() <= 1) return;
		if (!is_file_use(t))
			for (auto& p : (t || tgf_parser::dir_pair)())
			for (auto& lst : (p || tgf_parser::dir_list)())
			for (auto& a : (lst || tgf_parser::dir_arg)())
				if (auto u = a | tgf_parser::use_file; u.has_value()) {
					auto [line, col] = position(u);
					report_at(unit_, true, code::invalid_argument,
						messages::use_file_elsewhere, line, col,
						{ label::name, name });
					return;
				}

		if      (name == "use")        use_dir(t);
		// a used file gives no start and selects no variant
		else if (name == "start")      { if (is_root()) start_dir(t); }
		else if (name == "trim")       trim_dir(t);
		else if (name == "inline")     inline_dir(t);
		else if (name == "disable")    disable_dir(t);
		else if (name == "ambiguous")  ambiguous_dir(t);
		else if (name == "enable")     enable_dir(t);
		else if (name == "highlight")  highlight_dir(t);
		else if (name == "dynamic")    dynamic_dir(t);
		else if (name == "variants")   variants_dir(t);
		else if (name == "variant")    { if (is_root()) variant_dir(t); }
		else if (name == "regular")    regular_dir(t);
		else if (name == "api")        api_dir(t);
		else if (name == "escape") {
			if (!escape_prescanned_) escape_dir(t);
		}
		else if (diag) diag->warning(messages::unknown_directive,
			{{ label::name, name }});
	}

	// ---- per-directive handlers ----

	// @variants name: g1, g2; other: g3. defines one profile per pair
	void variants_dir(const trv& t) {
		auto bad_form = [this](const std::string& text) {
			if (diag) diag->error(code::invalid_argument,
				messages::invalid_variant_profile,
				{{ label::name, text }});
		};
		// a word before the first pair has no colon
		auto cmds = (t || tgf_parser::directive_cmd)();
		if (!cmds.empty()) return bad_form(span_text(cmds.front()));
		auto pairs = (t || tgf_parser::dir_pair)();
		if (pairs.empty()) return bad_form(span_text(t));
		for (auto& p : pairs) {
			auto lists = (p || tgf_parser::dir_list)();
			std::vector<std::string> names, guards;
			if (lists.size() == 2) {
				for (auto& a : (lists[0] || tgf_parser::dir_arg)())
					names.push_back(dir_arg_text(
						a | trv::only_child));
				for (auto& a : (lists[1] || tgf_parser::dir_arg)())
					guards.push_back(dir_arg_text(
						a | trv::only_child));
			}
			if (names.size() != 1 || guards.empty()) {
				bad_form(span_text(p));
				continue;
			}
			const std::string& name = names.front();
			const std::string head = name + "=";
			if (std::ranges::any_of(own_.get<option_list>("variants"),
				[&head](const std::string& e) {
					return e.starts_with(head); }))
			{
				if (diag) diag->error(code::invalid_argument,
					messages::variant_defined_twice,
					{{ label::name, name }});
				continue;
			}
			std::vector<std::string> entries;
			for (const auto& g : guards) entries.push_back(head + g);
			edit_list("variants", entries);
			if (first_variant.empty() && is_root()) first_variant = name;
		}
	}

	// @variant name. selects a profile
	void variant_dir(const trv& t) {
		std::vector<std::string> args = dynamic_cmd_words(t);
		for (auto& p : (t || tgf_parser::dir_pair)())
		for (auto& lst : (p || tgf_parser::dir_list)())
		for (auto& a : (lst || tgf_parser::dir_arg)())
			args.push_back(dir_arg_text(a | trv::only_child));
		if (args.size() != 1) {
			if (diag) diag->error(code::invalid_argument,
				messages::invalid_variant_profile,
				{{ label::name, span_text(t) }});
			return;
		}
		set_option("variant", args.front());
	}

	// @escape name. selects the escape profile of the terminals
	void escape_dir(const trv& t) {
		std::vector<std::string> args = dynamic_cmd_words(t);
		for (auto& p : (t || tgf_parser::dir_pair)())
		for (auto& lst : (p || tgf_parser::dir_list)())
		for (auto& a : (lst || tgf_parser::dir_arg)())
			args.push_back(dir_arg_text(a | trv::only_child));
		const std::string name = args.size() == 1 ? args.front()
			: span_text(t);
		idni::escapes::profile p;
		if      (name == "tgf")    p = idni::escapes::tgf_string;
		else if (name == "json")   p = idni::escapes::json;
		else if (name == "c_like") p = idni::escapes::c_like;
		else if (name == "csv")    p = idni::escapes::csv;
		else {
			if (diag) diag->error(code::invalid_argument,
				messages::unknown_escape_profile,
				{{ label::name, name }});
			return;
		}
		escape_name_ = name;
		string_profile_ = char_profile_ = p;
		char_profile_.delim = '\'';
	}

	// @api name. or @api name :shape, key=value, ... .
	void api_dir(const trv& t) {
		const auto [line, col] = position(t);
		auto fail = [&](std::string_view msg, const std::string& target,
			const std::string& option)
		{
			if (!diag) return;
			if (option.empty()) diag->error(code::invalid_argument, msg, {
				{ label::target, target },
				{ label::line, line }, { label::col, col } });
			else diag->error(code::invalid_argument, msg, {
				{ label::target, target }, { label::option, option },
				{ label::line, line }, { label::col, col } });
		};
		// each list holds the texts of its arguments, and a target or a
		// shape is one plain symbol
		std::vector<std::vector<std::string>> lists;
		bool plain = true;
		for (auto& p : (t || tgf_parser::dir_pair)())
		for (auto& lst : (p || tgf_parser::dir_list)()) {
			auto& args = lists.emplace_back();
			for (auto& a : (lst || tgf_parser::dir_arg)()) {
				auto c = a | trv::only_child;
				if (args.empty() && (c | trv::nonterminal)
					!= tgf_parser::dir_sym) plain = false;
				args.push_back(dir_arg_text(c));
			}
		}
		const auto words = dynamic_cmd_words(t);
		const size_t pairs = (t || tgf_parser::dir_pair)().size();
		std::string target, shape;
		std::vector<std::string> options;
		if (words.size() == 1 && lists.empty()) target = words.front();
		else if (words.empty() && pairs == 1 && plain
			&& lists.front().size() == 1)
		{
			target = lists.front().front();
			if (lists.size() == 2) {
				shape = lists[1].front();
				options.assign(lists[1].begin() + 1, lists[1].end());
			}
		}
		else return fail(messages::api_form, !words.empty() ? words.front()
			: !lists.empty() ? lists.front().front() : std::string(),
			span_text(t));
		target = rule_name(target);
		api_override o;
		if (auto p = idni::detail::read_api_override(shape, options, o))
			return fail(p->message, target, p->option);
		if (!api_places_.emplace(target, std::pair{ line, col }).second)
			return fail(messages::api_target_twice, target, {});
		edit_list("api", { idni::detail::api_entry(target, o) });
	}

	// the pre-pass collects the classes, and a whole-file load expands each
	// used file before the build
	void use_dir(const trv& t) {
		if (!presplit_ || !is_file_use(t)) return;
		if (auto form = file_use_form(t)) import_presplit(std::move(*form), t);
	}



	void start_dir(const trv& t) {
		auto a = t | tgf_parser::dir_pair | tgf_parser::dir_list
			   | tgf_parser::dir_arg;
		if (!a.has_value()) return;
		auto s = dir_arg_text(a | trv::only_child);
		if (s.empty()) return;
		set_option("start", s);
	}

	void trim_dir(const trv& t) {
		auto args = dir_sym_args(t);
		if (args.size() >= 2 && args[0] == "all"
			&& args[1] == "terminals")
			trim_all_terminals(t);
		else if (args.size() >= 1 && args[0] == "children")
			trim_children(t);
		else
			trim_simple(t);
	}

	void trim_simple(const trv& t) {
		auto args = dir_sym_args(t);
		edit_list("trim", rule_names(args));
	}

	void trim_all_terminals(const trv& t) {
		set_option("trim-terminals", true);
		auto args = dir_sym_args(t);
		// check for optional "except children of" keywords
		bool has_except = false;
		for (size_t i = 0; i + 2 < args.size(); ++i)
			if (args[i] == "except"
				&& args[i+1] == "children"
				&& args[i+2] == "of")
				has_except = true;
		if (!has_except) return;
		std::vector<std::string> names;
		for (auto& p :
			(t || tgf_parser::dir_pair)())
		for (auto& lst :
			(p || tgf_parser::dir_list)())
		for (auto& a :
			(lst || tgf_parser::dir_arg)())
			names.push_back(dir_arg_text(a | trv::only_child));
		edit_list("dont-trim-terminals-of", rule_names(names));
	}

	void trim_children(const trv& t) {
		auto args = dir_sym_args(t);
		bool terminals = (args.size() >= 2
			&& args[1] == "terminals");
		std::vector<std::string> names;
		for (auto& p :
			(t || tgf_parser::dir_pair)())
		for (auto& lst :
			(p || tgf_parser::dir_list)())
		for (auto& a :
			(lst || tgf_parser::dir_arg)())
			names.push_back(dir_arg_text(a | trv::only_child));
		edit_list(terminals ? "trim-children-terminals"
			: "trim-children", rule_names(names));
	}

	void inline_dir(const trv& t) {
		auto args = dir_sym_args(t);
		for (size_t i = 0; i + 1 < args.size(); ++i)
			if (args[i] == "char"
				&& (args[i+1] == "class"
					|| args[i+1] == "classes"))
			{
				set_option("inline-char-classes", true);
			}
		std::vector<std::string> entries;
		for (auto& p :
			(t || tgf_parser::dir_pair)())
		for (auto& lst :
			(p || tgf_parser::dir_list)())
		for (auto& a :
			(lst || tgf_parser::dir_arg)())
		{
			auto child =
				a | trv::only_child;
			if ((child
				| trv::nonterminal)
				== tgf_parser::tree_path)
			{
				std::string path;
				for (auto& s :
				 (child
				  || tgf_parser::dir_sym)())
				{
					if (!path.empty()) path += " > ";
					path += rule_name(dir_arg_text(s));
				}
				if (!path.empty())
					entries.push_back(std::move(path));
			}
			else {
				auto txt = dir_arg_text(child);
				if (txt != "char" && txt != "class"
					&& txt != "classes")
					entries.push_back(rule_name(txt));
			}
		}
		if (!entries.empty()) edit_list("inline", entries);
	}

	void disable_dir(const trv& t) {
		for (auto& a : dir_sym_args(t)) {
			// productions is a keyword, not a guard
			if (a == "productions") continue;
			if (a == "disambiguation") {
				set_option("auto-disambiguate", false);
			} else edit_list("enabled-productions", { a }, false);
		}
	}

	// @regular a, b. or @regular except a, b. or @regular off.
	void regular_dir(const trv& t) {
		auto args = dir_sym_args(t);
		if (args.size() == 1 && args[0] == "off")
			set_option("regular-scan", false);
		else if (!args.empty() && args[0] == "except")
			edit_list("regular-except",
				rule_names({ args.begin() + 1, args.end() }));
		else edit_list("regular", rule_names(args));
	}

	void ambiguous_dir(const trv& t) {
		auto args = dir_sym_args(t);
		edit_list("nodisambig-list", rule_names(args));
	}

	void enable_dir(const trv& t) {
		for (auto& a : dir_sym_args(t)) {
			// productions is a keyword, not a guard
			if (a == "productions") continue;
			if (a == "disambiguation") {
				set_option("auto-disambiguate", true);
			} else edit_list("enabled-productions", { a });
		}
	}

	void highlight_dir(const trv& t) {
		for (auto& p : (t || tgf_parser::dir_pair)()) {
			std::vector<trv> lists;
			for (auto& lst :
				(p || tgf_parser::dir_list)())
				lists.push_back(lst);
			if (lists.size() == 1) {
				std::vector<std::string> args;
				for (auto& a :
					(lists[0] || tgf_parser::dir_arg)())
					args.push_back(dir_arg_text(
						a | trv::only_child));
				if (args.size() == 1 && args[0] == "auto") {
					set_option("highlight-auto", true);
					continue;
				}
				if (diag) for (auto& a : args)
					diag->warning(
						messages::unknown_directive_argument,
						{{ label::name, a }});
				continue;
			}
			std::string type_name;
			for (auto& a :
				(lists[0] || tgf_parser::dir_arg)())
				type_name = dir_arg_text(
					a | trv::only_child);
			if (type_name.empty()) continue;
			if (type_name == "variant") {
				highlight_variant_dir(p, lists[1]);
				continue;
			}
			if (!is_highlight_token_type(type_name)) {
				if (diag) diag->warning(
					messages::unknown_highlight_type,
					{{ label::type_name, type_name }});
				continue;
			}
			std::vector<std::string> entries;
			for (auto& a :
				(lists[1] || tgf_parser::dir_arg)()) {
				auto nt = a | trv::only_child | trv::nonterminal;
				std::string n = highlight_arg_text(a);
				if (n.empty()) continue;
				if (nt == tgf_parser::dir_sym) n = rule_name(n);
				entries.push_back(type_name + ": " + n);
				if (nt == tgf_parser::dir_sym
					&& n.find('*') == std::string::npos)
					highlight_plain_names.insert(n);
			}
			if (!entries.empty()) edit_list("highlight", entries);
		}
	}

	// a name, a tree path or a treemr pattern of one @highlight dir_arg
	std::string highlight_arg_text(const trv& a) {
		auto child = a | trv::only_child;
		auto nt = child | trv::nonterminal;
		if (nt == tgf_parser::tree_path
			|| nt == tgf_parser::treemr_pattern)
			return span_text(child);
		if (nt == tgf_parser::terminal_string)
			return '"' + idni::to_std_string(dynamic_value(a)) + '"';
		return dir_arg_text(child);
	}

	// @highlight variant: head, pattern. names the head rule and the
	// pattern whose match gives the variant of a text
	void highlight_variant_dir(const trv& pair, const trv& list) {
		auto args = (list || tgf_parser::dir_arg)();
		std::string head, pattern;
		if (args.size() == 2 && (args[0] | trv::only_child
			| trv::nonterminal) == tgf_parser::dir_sym)
		{
			head = rule_name(dir_arg_text(args[0] | trv::only_child));
			pattern = highlight_arg_text(args[1]);
		}
		if (head.empty() || pattern.empty()) {
			if (diag) diag->warning(messages::highlight_variant_form,
				{{ label::name, span_text(pair) }});
			return;
		}
		highlight_variant_head = head;
		set_option("highlight-variant", option_list{ head, pattern });
	}



	void dynamic_dir(const trv& t) {
		std::vector<std::string> words = dynamic_cmd_words(t);

		std::vector<std::vector<trv>> pairs;
		for (auto& p : (t || tgf_parser::dir_pair)()) {
			std::vector<trv> args;
			for (auto& lst : (p || tgf_parser::dir_list)())
			for (auto& c : (lst | trv::children)()) {
				if ((c | trv::nonterminal)
					!= tgf_parser::dir_arg) continue;
				args.push_back(c);
			}
			pairs.push_back(std::move(args));
		}

		auto declare = [&](const std::basic_string<C>& name) {
			if (name.empty()) return;
			dynamic_names.insert(idni::to_std_string(name));
			edit_list("dynamic", { idni::to_std_string(name) + "=" });
		};
		auto add_values = [&](const std::basic_string<C>& name,
			const std::vector<trv>& args)
		{
			if (name.empty()) return;
			const std::string head = idni::to_std_string(name) + "=";
			dynamic_names.insert(idni::to_std_string(name));
			std::vector<std::string> entries;
			for (auto& a : args) {
				auto v = dynamic_value(a);
				// an empty value would make the nonterminal nullable
				if (v.empty()) {
					if (diag) diag->error(code::invalid_argument,
						messages::dynamic_empty_value,
						{{ label::name,
							idni::to_std_string(name) }});
					continue;
				}
				entries.push_back(head + idni::to_std_string(v));
			}
			edit_list("dynamic", entries);
		};
		auto pair_name = [&](const std::vector<trv>& args) {
			if (args.empty()) return std::basic_string<C>{};
			return from_str<C>(rule_name(
				dir_arg_text(args.front() | trv::only_child)));
		};
		// a bare declaration pair names exactly one nonterminal;
		// use ';' to separate names, not ','
		auto declare_pair = [&](const std::vector<trv>& args) {
			if (args.size() > 1) {
				if (diag) diag->error(code::invalid_argument,
					messages::dynamic_names_need_semicolon);
				return;
			}
			declare(pair_name(args));
		};

		size_t pi = 0;
		if (!words.empty() && words.back() == "defaults"
			&& words.size() >= 2)
		{
			auto name = from_str<C>(rule_name(words[words.size() - 2]));
			if (pi < pairs.size()) add_values(name, pairs[pi++]);
			else declare(name);
			for (; pi < pairs.size(); ++pi)
				declare_pair(pairs[pi]);
		} else {
			for (auto& w : words) declare(from_str<C>(rule_name(w)));
			for (auto& args : pairs) declare_pair(args);
		}
	}
		void production(const trv& t) {
			//print_node(std::cout, t.value()) << "\n";
			auto head = head_name(dir_arg_text(t | tgf_parser::sym),
				t | tgf_parser::sym);
			if (!head) return;
			prods_t sym(nts(*head));
			std::string guard(dir_arg_text(
				t | tgf_parser::production_guard
					| tgf_parser::sym));
			if (guard.size()) {
				sym.back().guard = guard;
				// DBG(std::cout << "sym: (" << sym << ") guard: " << guard << "\n";)
			}
			const bool rec = descs_ != nullptr;
			if (rec) frames_.push_back({ .alts = &describe(sym).alts,
				.guard = guard });
			rule_ = sym.to_lit().to_std_string();
			alternation(sym, t | tgf_parser::alternation);
			if (rec) frames_.pop_back();
		}
		void alternation(const prods_t& sym, const trv& t) {
			//print_node(std::cout << "alternation: ", t.value()) << "\n";
			auto cs = (t || tgf_parser::conjunction)();
			// an alternation with negations only is one mistake
			const bool one = std::all_of(cs.begin(), cs.end(),
				[this](const trv& c) { return negations_only(c); });
			for (size_t i = 0; i != cs.size(); ++i) {
				if (recording()) open_alternative();
				ps(sym, conjunction(sym, cs[i]));
				if (one ? i == 0 : negations_only(cs[i]))
					add_negation_only_place(sym, cs[i]);
			}
		}
		/// Only the end of the load knows the start, which can have
		/// negations only.
		void add_negation_only_place(const prods_t& head, const trv& at) {
			auto [line, col] = position(at);
			negation_only_places_.push_back({
				head.to_lit().to_std_string(), rule_, line, col, unit_ });
		}
		bool recording() const { return descs_ && !frames_.empty(); }
		rule_description<C, T>& describe(const prods_t& head) {
			const lit_t l = head.to_lit();
			auto& d = (*descs_)[l.n()];
			d.head = l;
			return d;
		}
		void open_alternative() {
			auto& f = frames_.back();
			f.alts->push_back({ .guard = f.guard });
			f.cur = f.alts->size() - 1;
		}
		void append_last() {
			if (!recording() || !last_) return;
			auto& f = frames_.back();
			if (!f.mute)
				(*f.alts)[f.cur].elements.push_back(std::move(*last_));
			last_.reset();
		}
		/// A group in an optional, a repeat, a lookahead or a negation gives
		/// its alternatives directly.
		void wrap_last(form k, uint8_t min = 0) {
			if (!recording() || !last_) return;
			element e{ .f = k, .min = min };
			if (last_->f == form::group) e.alts = std::move(last_->alts);
			else e.alts.push_back({ .elements = { std::move(*last_) } });
			last_ = std::move(e);
		}
		template <typename F>
		prods_t record_group(form k, uint8_t min, F lower) {
			if (!recording()) return lower();
			element e{ .f = k, .min = min };
			frames_.push_back({ .alts = &e.alts });
			prods_t r = lower();
			frames_.pop_back();
			last_ = std::move(e);
			return r;
		}
		prods_t record_symbol(prods_t p) {
			if (recording()) last_ = element{ .sym = p.to_lit() };
			return p;
		}
		/// A range gives the nonterminal of its class.
		prods_t record_terminal(prods_t p) {
			if (!recording()) return p;
			element e{ .f = form::terminal };
			// the empty string "" gives no production
			const auto* d = p.empty() ? nullptr : &top<C, T>(p);
			if (d && d->size() == 1 && d->begin()->size() == 1) {
				const auto& ls = *d->begin()->begin();
				if (ls.size() == 1 && ls[0].nt())
					e = element{ .sym = ls[0] };
				else for (const auto& l : ls) e.text.push_back(l);
			}
			last_ = std::move(e);
			return p;
		}
		/// A label is a rule of its own. A group gives its alternatives.
		void describe_label(const prods_t& nt) {
			auto& d = describe(nt);
			if (last_->f == form::group)
				for (auto& a : last_->alts) d.alts.push_back(std::move(a));
			else d.alts.push_back({ .elements = { std::move(*last_) } });
			last_ = element{ .label = true, .sym = nt.to_lit() };
		}
		prods_t optional(const prods_t& sym, const prods_t& t)
		{
			auto nn = get_new_name(sym);
			return ps(nn, t), ps(nn, nul), nn;
		}
		// Repetitions expand left-recursively: the Earley parser
		// completes a left-recursive list in linear time, a
		// right-recursive one in about n^3 (a 1 200-character run of
		// single-character items took ~30 s). Same language; the
		// helper is inlined, so the parsed tree is the same either way.
		prods_t repeat(const prods_t& sym, const prods_t& t) {
			auto nn = get_new_name(sym);
			return ps(nn, t | (nn + t)), nn;
		}
		prods_t none_or_repeat(const prods_t& sym, const prods_t& t) {
			auto nn = get_new_name(sym);
			return ps(nn, (nn + t) | nul), nn;
		}
		prods_t group(const prods_t& sym, const trv& t) {
			auto nn = get_new_name(sym);
			alternation(nn.to_lit(), t | tgf_parser::alternation);
			return nn;
		}
		prods_t optional_group(const prods_t& sym, const trv& t)
		{
			warn_lookahead_only(sym, t);
			auto nn = get_new_name(sym);
			alternation(nn.to_lit(), t | tgf_parser::alternation);
			return ps(nn, nul), nn;
		}
		prods_t repeat_group(const prods_t& sym, const trv& t) {
			warn_lookahead_only(sym, t);
			auto nn = get_new_name(sym);
			auto nr = get_new_name(sym);
			alternation(nr.to_lit(), t | tgf_parser::alternation);
			return ps(nn, nr | (nn + nr)), nn;
		}
		std::basic_string<C> unescape(const std::string& s,
			const idni::escapes::profile& p, const trv& at)
		{
			auto dec = decode_escapes<idni::escapes::decoded>(s, p);
			if (!dec.has_value()) {
				report_decode(dec.report(), at);
				return {};
			}
			return from_str<C>(std::move(dec).value());
		}
		static size_t first_backslash(const std::string& s) {
			const size_t at = s.find('\\');
			return at == std::string::npos ? 0 : at;
		}
		// The csv decoder reads a backslash as text, so a profile with
		// no backslash escape refuses each escape here.
		template <typename R>
		R decode_escapes(const std::string& s,
			const idni::escapes::profile& p)
		{
			if (p.prefix != '\\') {
				R r;
				r.error(code::invalid_argument,
					messages::escape_not_in_profile,
					{{ label::loc, first_backslash(s) },
						{ label::name, escape_name_ }});
				return r;
			}
			if constexpr (std::is_same_v<R, idni::escapes::u32decoded>)
				return idni::escapes::u32decode(s, p);
			else return idni::escapes::decode(s, p);
		}
		// Raw grammar text is UTF-8. A char32_t grammar matches its code
		// points, and a char grammar matches its bytes.
		prods_t raw_text(const std::string& txt) {
			if constexpr (std::is_same_v<T, char32_t>) {
				const std::u32string u = to_u32string(txt);
				return prods_t(std::vector<T>(u.begin(), u.end()));
			} else return prods_t(txt);
		}
		// A char32_t grammar matches a \u or \U escape as one code point,
		// and a char grammar matches its UTF-8 bytes. \x is one byte value.
		prods_t escaped_text(const std::string& txt,
			const idni::escapes::profile& p, const trv& at)
		{
			if constexpr (std::is_same_v<T, char32_t>) {
				auto dec = decode_escapes<
					idni::escapes::u32decoded>(txt, p);
				if (!dec.has_value()) {
					report_decode(dec.report(), at);
					return prods_t(std::vector<T>{});
				}
				const std::u32string u = std::move(dec).value();
				return prods_t(std::vector<T>(u.begin(), u.end()));
			} else return prods_t(unescape(txt, p, at));
		}
		/// The text of a terminal_char and true when it is an escape.
		std::pair<std::string, bool> terminal_char_text(const trv& t) {
			auto c = t | tgf_parser::unescaped_c;
			if (c.has_value()) {
				auto txt = c | trv::terminals;
				// escape_char/unescaped_c may be span-only
				// leaves; extract from source position
				if (txt.empty()) txt = span_text(c);
				return { txt, false };
			}
			c = t | tgf_parser::escaped_c;
			auto txt = c | trv::terminals;
			// escaped_c children (escape_char etc.) may be
			// span-only; extract full escape sequence from
			// the escaped_c span
			if ((txt.empty() || txt.size() == 1))
				if (auto st = span_text(c); !st.empty())
					txt = std::move(st);
			return { txt, true };
		}
		prods_t terminal_char(const trv& t) {
			auto [txt, escaped] = terminal_char_text(t);
			return escaped ? escaped_text(txt, char_profile_,
					t | tgf_parser::escaped_c)
				: raw_text(txt);
		}
		/// The values of one end of a range, as a single terminal gives
		/// them: code points or bytes. Raw text cannot hold a surrogate,
		/// so only an escape can give one, as a decoder error.
		idni::escapes::u32decoded range_end(const trv& t) {
			auto [txt, escaped] = terminal_char_text(t);
			idni::escapes::u32decoded r;
			if constexpr (std::is_same_v<T, char>) {
				auto bytes_of = [](std::string_view s) {
					std::u32string v;
					v.reserve(s.size());
					for (const char c : s)
						v.push_back(static_cast<unsigned char>(c));
					return v;
				};
				if (!escaped) {
					r.emplace(bytes_of(txt));
					return r;
				}
				auto dec = decode_escapes<
					idni::escapes::decoded>(txt, char_profile_);
				if (!dec.has_value()) return idni::escapes::
					u32decoded(std::move(dec).report());
				r.emplace(bytes_of(*dec));
				return r;
			} else {
				if (escaped) return decode_escapes<
					idni::escapes::u32decoded>(txt, char_profile_);
				r.emplace(to_u32string(txt));
				return r;
			}
		}
		// A range is a class of the stable name, so the same range in two
		// rules is one nonterminal, and the char-classes option keeps it.
		prods_t terminal_range(const trv& t) {
			using idni::diagnostics::attr_in;
			auto ends = (t || tgf_parser::terminal_char)();
			// the position counts from the source start, so only an
			// error pays for it
			auto error = [&](code c, std::string_view msg,
				const std::optional<attr_in>& last = {})
			{
				if (!diag) return nul;
				const auto [line, col] = position(t);
				const std::string v = span_text(t);
				report_at(unit_, true, c, msg, line, col,
					{ label::value, v }, last);
				return nul;
			};
			if (ends.size() != 2) return nul;
			auto lo = range_end(ends[0]), hi = range_end(ends[1]);
			// a char class holds bytes, so 'é' (two bytes) is no end
			if constexpr (std::is_same_v<T, char>)
				if (lo.has_value() && hi.has_value()
					&& (lo->size() != 1 || hi->size() != 1))
				{
					auto bad_end = [&](auto end_label, const trv& end) {
						error(code::invalid_argument,
							messages::char_class_range_byte,
							attr_in(end_label, span_text(end)));
					};
					if (lo->size() != 1) bad_end(label::from, ends[0]);
					if (hi->size() != 1) bad_end(label::to, ends[1]);
					return nul;
				}
			if (!lo.has_value() || !hi.has_value()
				|| lo->size() != 1 || hi->size() != 1)
			{
				if (!diag) return nul;
				// a decoder error has no position, so it goes under
				// the range error, which has one
				auto scope = diag->open("range", code::info_scope);
				error(code::invalid_argument,
					messages::char_class_range_end);
				for (auto* end : { &lo, &hi })
					if (!end->has_value())
						diag->append(std::move(*end).report());
				return nul;
			}
			const char32_t l = (*lo)[0], h = (*hi)[0];
			if (l > h) return error(code::invalid_argument,
				messages::char_class_range_reversed);
			// for a terminal type whose decoder can pass its limit: no
			// char or char32_t end reaches this check
			if (h > char_class_range_limit<T>())
				return error(code::out_of_range,
					messages::char_class_range_too_high,
					attr_in(label::limit, detail::code_point_text(
						char_class_range_limit<T>())));
			const size_t before = cc.ranges.size();
			auto nt = add_char_class_range<C, T>(cc, nts, l, h);
			if (!nt.has_value()) {
				if (diag) diag->append(std::move(nt).report());
				return nul;
			}
			if (cc.ranges.size() != before) range_entries_.push_back(
				detail::range_text(cc.ranges.at(*nt))
				+ std::string(detail::char_class_as)
				+ to_std_string(nts.get(*nt)));
			return prods_t(lit_t(*nt, &nts));
		}
		// A run of escapes decodes in one call, so a UTF-16 surrogate
		// pair of json gives one code point.
		prods_t terminal_string(const trv& t) {
			prods_t r{};
			std::string run;
			// the loc of a decoder error counts from the first escape
			trv run_start = t;
			auto flush = [&] {
				if (run.empty()) return;
				r = r + escaped_text(run, string_profile_, run_start);
				run.clear();
			};
			for (auto& ch : (t | trv::children)()) {
				if ((ch | trv::nonterminal) == tgf_parser::unescaped_s) {
					flush();
					auto txt = ch | trv::terminals;
					// unescaped_s may be a span-only leaf
					if (txt.empty()) txt = span_text(ch);
					r = r + raw_text(txt);
				}
				else {
					auto txt = (ch | tgf_parser::escaped_s)
						| trv::terminals;
					// escaped_s children may be span-only;
					// extract from escaped_s span
					if ((txt.empty() || txt.size() == 1))
						if (auto st = span_text(ch); !st.empty())
							txt = std::move(st);
					if (run.empty()) run_start = ch;
					run += txt;
				}
			}
			flush();
			// an empty quoted string matches no character, as null does
			return r.empty() ? nul : r;
		}
		prods_t terminal_hex(const trv& t) {
			auto digits = dir_arg_text(t | tgf_parser::hex_bytes);
			std::string bytes;
			if (digits.size() == 1) {
				bytes.push_back(
					(char)idni::escapes::hex_val(digits[0]));
			} else {
				for (size_t i = 0; i + 1 < digits.size(); i += 2) {
					auto hi = idni::escapes::hex_val(digits[i]);
					auto lo = idni::escapes::hex_val(digits[i+1]);
					bytes.push_back(
						(char)((hi << 4) | lo));
				}
			}
			return prods_t(from_str<C>(bytes));
		}
		/// The shared rule @p name with the body @p body.
		prods_t icase_rule(const std::string& name, const prods_t& body) {
			prods_t nn(nts(from_str<C>(name)));
			if (icase_rules_.insert(name).second) ps(nn, body);
			return nn;
		}
		// One rule for each letter, so the char class analysis can make
		// it a class, and 'a'/i can be a lookahead argument.
		prods_t icase_letter(T lower) {
			const T upper = static_cast<T>(lower - T('a') + T('A'));
			return icase_rule(std::string("__E_icase_")
				+ static_cast<char>(lower),
				prods_t(lower) | prods_t(upper));
		}
		/// @p p with each ASCII letter as the alternative of its cases.
		/// A literal of more characters is one rule, so a printer can
		/// show its source form.
		prods_t icase(const prods_t& p) {
			const auto& d = top<C, T>(p);
			if (d.size() != 1 || d.begin()->size() != 1) return p;
			// a bad escape gives a literal with no character
			if (d.begin()->begin()->empty()) return p;
			prods_t r{};
			std::string name = "__E_icase";
			size_t count = 0;
			bool letter = false;
			for (const lit_t& l : *d.begin()->begin()) {
				if (l.nt() || l.is_null()) return p;
				T c = l.t();
				if (c >= T('A') && c <= T('Z'))
					c = static_cast<T>(c - T('A') + T('a'));
				const bool is_letter = c >= T('a') && c <= T('z');
				letter = letter || is_letter;
				r = r + (is_letter ? icase_letter(c) : prods_t(l));
				char hex[16];
				std::snprintf(hex, sizeof hex, "_%04X", static_cast<
					unsigned>(static_cast<std::make_unsigned_t<T>>(c)));
				name += hex, ++count;
			}
			return letter && count > 1 ? icase_rule(name, r) : r;
		}
		prods_t terminal(const trv& t) {
			//print_node(std::cout << "terminal: ", t.value()) << "\n";
			auto c = t | trv::first;
			auto nt = c | trv::nonterminal;
			if (nt == tgf_parser::terminal_hex)
				return record_terminal(terminal_hex(c));
			if (nt == tgf_parser::terminal_range)
				return record_terminal(terminal_range(c));
			prods_t r = record_terminal(nt == tgf_parser::terminal_char
				? terminal_char(c) : terminal_string(c));
			return (t | tgf_parser::icase).has_value() ? icase(r) : r;
		}
		prods_t term(const prods_t& sym, const trv& t) {
			//print_node(std::cout << "term: ", t.value()) << "\n";
			auto x = t | trv::only_child;
			//std::cout << "term: " << (x | trv::nonterminal) << std::endl;
			switch (x | trv::nonterminal) {
			case tgf_parser::sym: {
				auto s = dir_arg_text(x);
				if (s == "null") return record_symbol(nul);
				return record_symbol(prods_t(nts(rule_name(s))));
			}
			case tgf_parser::terminal: return terminal(x);
			case tgf_parser::group:
				return record_group(form::group, 0,
					[&] { return group(sym, x); });
			case tgf_parser::optional_group:
				return record_group(form::optional, 0,
					[&] { return optional_group(sym, x); });
			case tgf_parser::repeat_group:
				return record_group(form::repeat, 1,
					[&] { return repeat_group(sym, x); });
			default: assert(false);
			}
			return {};
		}
		prods_t shorthand_rule(const prods_t& sym, const trv& t) {
			//print_node(std::cout << "shorthand_rule: ", t.value()) << "\n";
			auto f = t | tgf_parser::factor;
			auto s = dir_arg_text(t | tgf_parser::sym);
			auto nt = nts(head_name(s, t | tgf_parser::sym).value_or(s));
			last_.reset();
			std::string outer = std::exchange(rule_, nt.to_std_string());
			ps(nt, factor(sym, f));
			if (is_negation(f)) add_negation_only_place(nt, t);
			rule_ = std::move(outer);
			if (recording() && last_) describe_label(prods_t(nt));
			return nt;
		}
		prods_t factor(const prods_t& sym, const trv& t,
			bool in_sequence = false)
		{
			//print_node(std::cout << "factor: ", t.value()) << "\n";
			auto f = t | trv::only_child;
			auto nt = f | trv::nonterminal;
			if (nt == tgf_parser::shorthand_rule)
				return shorthand_rule(sym, f);
			if (nt == tgf_parser::term) return term(sym, f);
			auto tn = f | tgf_parser::term;
			auto trm = term(sym, tn);
			const bool zero_width = lookahead_only(tn | trv::only_child);
			if (zero_width && nt == tgf_parser::neg) {
				if (diag) diag->error(
					idni::diagnostics::code::invalid_argument,
					messages::lookahead_negated,
					{{ label::name, sym.to_lit().to_std_string() }});
				return trm;
			}
			if (in_sequence && nt == tgf_parser::neg) {
				if (diag) {
					auto [line, col] = position(f);
					const std::string name =
						sym.to_lit().to_std_string();
					report_at(unit_, true, code::invalid_argument,
						messages::negation_in_sequence, line, col,
						{ label::name, name });
				}
				return trm;
			}
			if (zero_width && nt != tgf_parser::not_ahead
				&& nt != tgf_parser::ahead
				&& nt != tgf_parser::not_behind
				&& nt != tgf_parser::behind)
					warn_lookahead_only(sym);
			switch (nt) {
			case tgf_parser::optional:       wrap_last(form::optional); break;
			case tgf_parser::repeat:         wrap_last(form::repeat, 1); break;
			case tgf_parser::none_or_repeat: wrap_last(form::repeat); break;
			case tgf_parser::neg:            wrap_last(form::negation); break;
			case tgf_parser::not_ahead:
			case tgf_parser::ahead:
			case tgf_parser::not_behind:
			case tgf_parser::behind:         wrap_last(form::lookahead); break;
			default: break;
			}
			// null repeated is null, and a helper rule of it is ambiguous
			const bool null_term = trm.to_lit().is_null();
			switch (nt) {
			case tgf_parser::optional:
				return null_term ? trm : optional(sym, trm);
			case tgf_parser::repeat:
				return null_term ? trm : repeat(sym, trm);
			case tgf_parser::none_or_repeat:
				return null_term ? trm : none_or_repeat(sym, trm);
			case tgf_parser::neg:            return ~trm;
			case tgf_parser::not_ahead:
				return lookahead_rule(sym, trm, lookahead::not_ahead);
			case tgf_parser::ahead:
				return lookahead_rule(sym, trm, lookahead::ahead);
			case tgf_parser::not_behind:
				return lookahead_rule(sym, trm, lookahead::not_behind);
			case tgf_parser::behind:
				return lookahead_rule(sym, trm, lookahead::behind);
			default: assert(false);
			}
			return {};
		}
		// The argument becomes one literal, so the grammar can check that
		// it matches one character.
		prods_t lookahead_rule(const prods_t& sym, const prods_t& t,
			lookahead k)
		{
			prods_t arg = t;
			const auto& d = top<C, T>(t);
			if (!(d.size() == 1 && d.begin()->size() == 1
				&& d.begin()->begin()->size() == 1
				&& !d.begin()->begin()->neg))
			{
				arg = get_new_name(sym);
				ps(arg, t);
			}
			auto nn = get_new_name(sym, "__L_");
			ps(nn, k == lookahead::ahead ? ahead(arg)
				: k == lookahead::not_ahead ? not_ahead(arg)
				: k == lookahead::behind ? behind(arg) : not_behind(arg));
			return nn;
		}
		/// True when @p x, a group, matches only by its lookaheads.
		bool lookahead_only(const trv& x) {
			auto k = x | trv::nonterminal;
			if (k != tgf_parser::group && k != tgf_parser::optional_group
				&& k != tgf_parser::repeat_group) return false;
			std::vector<trv> todo{ x | tgf_parser::alternation };
			while (!todo.empty()) {
				trv a = todo.back();
				todo.pop_back();
				for (auto& c : (a || tgf_parser::conjunction)())
				for (auto& cc : (c || tgf_parser::concatenation)())
				for (auto& f : (cc || tgf_parser::factor)()) {
					auto fc = f | trv::only_child;
					auto fk = fc | trv::nonterminal;
					if (fk == tgf_parser::not_ahead
						|| fk == tgf_parser::ahead
						|| fk == tgf_parser::not_behind
						|| fk == tgf_parser::behind) continue;
					if (fk != tgf_parser::term) return false;
					auto grp = fc | trv::only_child;
					if ((grp | trv::nonterminal) != tgf_parser::group)
						return false;
					todo.push_back(grp | tgf_parser::alternation);
				}
			}
			return true;
		}
		/// A lookahead under an optional or a repetition always matches.
		void warn_lookahead_only(const prods_t& sym) {
			if (diag) diag->warning(messages::lookahead_no_effect,
				{{ label::name, sym.to_lit().to_std_string() }});
		}
		void warn_lookahead_only(const prods_t& sym, const trv& t) {
			if (lookahead_only(t)) warn_lookahead_only(sym);
		}
		prods_t concatenation(const prods_t& sym, const trv& t){
			//print_node(std::cout << "concatenation: ", t.value()) << "\n";
			auto fs = (t || tgf_parser::factor)();
			prods_t r{};
			for (auto& f : fs) {
				last_.reset();
				const prods_t x = factor(sym, f, fs.size() > 1);
				// null matches no character, so a sequence leaves it out
				// of the rule and of its description
				if (fs.size() == 1 || !x.to_lit().is_null())
					r = r + x, append_last();
				else last_.reset();
			}
			return r.empty() ? nul : r;
		}
		/// True when @p t, a concatenation, is one negation of a term
		/// that matches characters.
		bool lone_negation(const trv& t) {
			auto fs = (t || tgf_parser::factor)();
			return fs.size() == 1 && is_negation(fs[0]);
		}
		bool is_negation(const trv& t) {
			auto f = t | trv::only_child;
			return (f | trv::nonterminal) == tgf_parser::neg
				&& !lookahead_only(f | tgf_parser::term
							| trv::only_child);
		}
		/// True when no conjunct of @p t, a conjunction, gives the span
		/// that its negations check.
		bool negations_only(const trv& t) {
			auto cs = (t || tgf_parser::concatenation)();
			return std::all_of(cs.begin(), cs.end(),
				[this](const trv& c) { return lone_negation(c); });
		}
		prods_t conjunction(const prods_t& sym,	const trv& t) {
			//print_node(std::cout << "conjunction: ", t.value()) << "\n";
			prods_t r{};
			auto cs = (t || tgf_parser::concatenation)();
			// the description keeps the first positive conjunct, which
			// gives the children of the node
			size_t kept = 0;
			while (kept < cs.size() && lone_negation(cs[kept])) ++kept;
			if (kept == cs.size()) kept = 0;
			const bool rec = recording();
			if (rec && cs.size() > 1)
				(*frames_.back().alts)[frames_.back().cur]
					.conjunction = true;
			for (size_t i = 0; i != cs.size(); ++i) {
				const bool mute = rec ? frames_.back().mute : false;
				if (rec && i != kept) frames_.back().mute = true;
				r &= concatenation(sym, cs[i]);
				if (rec) frames_.back().mute = mute;
			}
			return r;
		}
		prods_t get_new_name(const prods_t& sym,
			const char* prefix = "__E_")
		{
			std::stringstream ss;
			ss << prefix << sym.to_lit().to_std_string()
								<< "_" << id++;
			//std::cout << "new name: " << id << " " << to_std_string(ss.str()) << "\n";
			return prods_t(nts(from_str<C>(ss.str())));
		}
	};
};

} // idni namespace

#if !defined(TAU_PARSER_BUILD_HEADER_ONLY) && !defined(TAU_PARSER_NO_TGF)
// explicit template instantiations to avoid recompilation
extern template struct idni::tgf<char, char>;
extern template struct idni::tgf<char, char32_t>;
#endif

#endif // __IDNI__PARSER__TGF_H__
