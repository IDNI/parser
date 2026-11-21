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
#include <vector>

#include "tgf_parser.generated.h"
#include "parser_strings.h"
#include "utility/devhelpers.h"
#include "utility/diagnostics.h"
#include "utility/escapes.h"
#include "utility/filesystem.h"
#include "utility/text_position.h"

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

	/// @p po with the shaping of the TGF grammar in the build. The builder
	/// reads only the shaped tree, so the build makes no second tree. The
	/// grammar of the parser outlives the result.
	static tgf_parser::parse_options load_parse_options(
		tgf_parser::parse_options po = {})
	{
		po.build_shaping =
			&tgf_parser::instance().get_grammar().opt().shaping;
		return po;
	}

	/// One loaded grammar text. Each span and each error of the build
	/// refers to the unit of its text.
	struct source_unit {
		std::basic_string<C> owned;
		std::basic_string_view<C> text;
		/// the name of the text in an error, empty for a text of no file
		std::string name;
		/// the key of the text in its load, the same for two names of it
		std::string identity;
		/// the name of the text in a source bundle: the path from the
		/// folder of the main text, which has an empty name
		std::string logical;
		std::vector<size_t> starts;
	};

	/// The texts of the used files by their logical names
	using source_map = std::map<std::string, std::basic_string<C>>;
	/// The main text of a load and the texts of its used files
	struct source_bundle {
		std::basic_string<C> main;
		source_map used;
	};

	/// A resolver gives the identity and the text of a name. The entry
	/// point of a load selects it, never a field of a request.
	struct source_resolver {
		virtual ~source_resolver() = default;
		/// The identity of @p name, as the unit @p from names it. A null
		/// @p from names the root of the load.
		virtual idni::diagnostics::result<std::string> identity(
			const std::string& name, const source_unit* from) const = 0;
		virtual idni::diagnostics::result<std::basic_string<C>> read(
			const std::string& identity) const = 0;
	};

	/// A resolver of local files, which reads only through the file layer.
	struct file_resolver : source_resolver {
		idni::diagnostics::result<std::string> identity(
			const std::string& name, const source_unit* from) const
			override
		{
			idni::diagnostics::result<std::string> r;
			auto c = r.merge_take(fs::canonical(fs::beside(
				from ? fs::to_path(from->identity) : fs::path{},
				fs::to_path(name))));
			if (!c) return r;
			return r.with_value(fs::to_utf8(*c));
		}
		idni::diagnostics::result<std::basic_string<C>> read(
			const std::string& identity) const override
		{
			idni::diagnostics::result<std::basic_string<C>> r;
			auto text = r.merge_take(fs::read(fs::to_path(identity)));
			if (!text) return r;
			return r.with_value(
				std::basic_string<C>(text->begin(), text->end()));
		}
	};

	/// A resolver of the texts of a map, which reads no file.
	struct map_resolver : source_resolver {
		std::map<std::string, std::basic_string<C>> texts;
		idni::diagnostics::result<std::string> identity(
			const std::string& name, const source_unit* from) const
			override
		{
			return idni::diagnostics::result<std::string>{}.with_value(
				fs::to_utf8(fs::lexically_normal(fs::beside(
					from ? fs::to_path(from->identity) : fs::path{},
					fs::to_path(name)))));
		}
		idni::diagnostics::result<std::basic_string<C>> read(
			const std::string& identity) const override
		{
			idni::diagnostics::result<std::basic_string<C>> r;
			auto it = texts.find(identity);
			if (it == texts.end()) return r.with_error(
				code::not_found, messages::import_source_missing,
				{{ label::path, identity }});
			return r.with_value(it->second);
		}
	};

	/// The error of @p why for a source that does not resolve or read, with
	/// its name as @p written. A directive adds its file and its place.
	static void source_error(idni::diagnostics::report& rep,
		const idni::diagnostics::report& why, std::string_view written,
		std::string_view from = {},
		std::optional<std::pair<size_t, size_t>> at = {})
	{
		using idni::diagnostics::attr_in;
		std::vector<attr_in> a;
		if (auto resolved = why.error_text_attr(label::path))
			a.emplace_back(label::path, *resolved);
		a.emplace_back(label::name, written);
		if (!from.empty()) a.emplace_back(label::from, from);
		if (at) {
			a.emplace_back(label::line, at->first);
			a.emplace_back(label::col, at->second);
		}
		if (auto e = why.error_attr(label::error_number))
			a.emplace_back(label::error_number, *e);
		// a node with a list of labels, which an error call cannot take
		rep.push_node(why.first_error_code(),
			rep.intern_dynamic(why.first_error_message()), 0, a);
		rep.pop_node();
	}

	/// The units and the resolver of one root load. The units keep their
	/// places, because the spans and the errors of the build point to them.
	struct load_context {
		std::unique_ptr<source_resolver> resolver;
		std::deque<source_unit> units{};
		/// A unit of a text that outlives the load.
		const source_unit& add_view(std::basic_string_view<C> text,
			std::string name, std::string identity)
		{
			auto& u = units.emplace_back();
			u.text = text;
			return finish(u, std::move(name), std::move(identity));
		}
		const source_unit& add(std::basic_string<C> text,
			std::string name, std::string identity)
		{
			auto& u = units.emplace_back();
			u.owned = std::move(text);
			u.text = u.owned;
			return finish(u, std::move(name), std::move(identity));
		}
		/// The root unit of the file @p name, or the error of its read.
		const source_unit* add_root_file(const std::string& name,
			idni::diagnostics::report& rep)
		{
			idni::diagnostics::result<void> r;
			auto id = r.merge_take(resolver->identity(name, nullptr));
			std::optional<std::basic_string<C>> text;
			if (id) text = r.merge_take(resolver->read(*id));
			if (!text) {
				rep.reset(label::grammar_load);
				source_error(rep, r.report(), name);
				return nullptr;
			}
			add(std::move(*text), name, std::move(*id));
			units.back().logical.clear();
			return &units.back();
		}
		/// The texts of this load, for a source bundle
		source_bundle bundle() const {
			source_bundle b;
			for (size_t i = 0; i != units.size(); ++i)
				if (i == 0) b.main = units[i].owned;
				else b.used.emplace(units[i].logical, units[i].owned);
			return b;
		}
	private:
		const source_unit& finish(source_unit& u, std::string name,
			std::string identity)
		{
			u.name = std::move(name);
			u.identity = std::move(identity);
			u.logical = u.identity;
			const auto t = u.text;
			u.starts = line_starts([t](size_t i) { return t[i]; },
				t.size());
			return u;
		}
	};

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

	struct grammar_builder {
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
		/// The directives of this load, so a load never writes into the
		/// repository of the thread.
		idni::options_repository own_;
		char_class_fns<T> cc;
		idni::diagnostics::report* diag = nullptr;
		// the code points of the parsed text, so a span indexes them
		std::u32string_view source_;
		/// the loaded text of the build, which outlives the builder
		const source_unit* unit_ = nullptr;
		/// only the @start, @variant and default profile of the root act
		const source_unit* root_unit_ = nullptr;
		load_context* ctx_ = nullptr;
		/// a presplit load builds each statement alone, so a used file
		/// loads at its directive
		bool presplit_ = false;
		bool stop_ = false;
		idni::diagnostics::result<grammar<C, T>>* res_ = nullptr;
		tgf_parser::parse_options po_{};
		/// each file of the chain of imports and the place of its import
		struct link { const source_unit* unit; size_t line = 0, col = 0; };
		std::vector<link> chain_{};
		/// the identities of the files that loaded to their end
		std::set<std::string> done_{};
		struct escape_state {
			std::string name;
			idni::escapes::profile string_profile, char_profile;
		};
		/// one parsed text: a used file keeps its tree and its code points
		struct part {
			const source_unit* unit;
			trv tree;
			std::u32string points;
			escape_state escape;
			htref keep{};
		};
		struct piece { size_t part; trv statement; };
		// the line and the column of the parsed text in its file, from 0
		size_t line_base_ = 0, col_base_ = 0;
		// the char-classes entries of the ranges, which g() adds at once
		std::vector<std::string> range_entries_;
		struct negation_only_place {
			std::string name; size_t line, col;
			const source_unit* unit;
		};
		std::vector<negation_only_place> negation_only_places_{};
		/// The @escape profile of the terminals, by its name
		std::string escape_name_ = "tgf";
		idni::escapes::profile string_profile_ = idni::escapes::tgf_string;
		idni::escapes::profile char_profile_ = idni::escapes::tgf_char;
		/// A presplit load reads each @escape before its first statement.
		bool escape_prescanned_ = false;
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
				escape(), {} });
			std::vector<piece> pieces;
			if (ctx_ && !presplit_) {
				chain_ = { { unit_ } };
				expand(parts, 0, pieces);
				if (diag && diag->has_error()) return;
			} else for (const auto& st : (t || tgf_parser::statement)())
				pieces.push_back({ 0, st });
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
		/// @p line and @p col are the line and the code point column of
		/// the statement start in its file, both from 0. @p at is the
		/// byte offset of the statement start.
		int parse(const char* s, size_t l, size_t line,
			idni::diagnostics::result<grammar<C, T>>& res,
			tgf_parser::parse_options po = {}, size_t col = 0,
			size_t at = 0)
		{
			po.start = tgf_parser::start_statement;
			po = load_parse_options(po);
			auto& p = tgf_parser::instance();
			auto r = p.parse(s, l, po);
			if (!r.found) {
				auto err = r.parse_error;
				// an input limit error has no syntax context, and the
				// report of the parse already holds it
				if (err.ctxt.empty() && r.report().has_error()) {
					res.append(std::move(r.report()));
					return 1;
				}
				if (err.line == 1) err.col += col;
				auto verbosity = po.error_verbosity;
				auto msg = err.to_str(verbosity, line);
				diag = &res.report();
				if (err.invalid_input) report_at(unit_, true,
					code::invalid_utf8, msg, line + err.line, err.col,
					{ label::loc, err.loc },
					idni::diagnostics::attr_in{ label::byte,
						at + err.input_pos });
				else report_at(unit_, true, code::parse_error, msg,
					line + err.line, err.col,
					{ label::loc, err.loc });
				return 1;
			}
			line_base_ = line, col_base_ = col;
			tref root = r.get_shaped_tree2();
			if (!r.report().empty()) res.append(std::move(r.report()));
			build(trv(root), &res.report(), r.get_terminals());
			line_base_ = 0, col_base_ = 0;
			return 0;
		}
		/// Apply each @escape of the statement at @p s, and nothing else.
		/// A statement that does not parse gets its error in the build.
		void prescan_escape(const char* s, size_t l,
			idni::diagnostics::result<grammar<C, T>>& res,
			tgf_parser::parse_options po)
		{
			po.start = tgf_parser::start_statement;
			po = load_parse_options(po);
			auto r = tgf_parser::instance().parse(s, l, po);
			if (!r.found) return;
			diag = &res.report();
			const std::u32string points = r.get_terminals();
			source_ = points;
			trv t(r.get_shaped_tree2());
			auto directives = (t || tgf_parser::statement)
				|| tgf_parser::directive;
			for (const auto& d : directives())
				if (dir_name(d) == "escape") escape_dir(d);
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
			// the bind pushes the directives through the codec, which
			// reports a name the grammar does not have
			{
				idni::options_scope scope(own_);
				keep(gr.bind_options());
				gr.unbind_options();
			}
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
		/// A start with negations only accepts each input that no negation
		/// matches. Below the start, also as a use of the start in a body,
		/// such a production has no span to check.
		void check_negation_only(const grammar<C, T>& gr) {
			if (!diag) return;
			const lit_t start = gr.start_literal();
			const std::string name_of_start = start.to_std_string();
			const bool start_valid = !start.nt()
				|| !gr.negation_only_errors(start).contains(start.n());
			for (const auto& [name, line, col, u] : negation_only_places_)
				if (name == name_of_start && start_valid)
					report_at(u, false, code::warning,
						messages::negation_only, line, col,
						{ label::name, name });
				else report_at(u, true, code::invalid_argument,
					messages::negation_only_below_start, line, col,
					{ label::name, name });
		}
		/// Report @p msg at @p line and @p col of the unit @p u, with its
		/// file when it has one, after @p first and before @p last.
		void report_at(const source_unit* u, bool error, code c,
			std::string_view msg, size_t line, size_t col,
			idni::diagnostics::attr_in first,
			std::optional<idni::diagnostics::attr_in> last = {})
		{
			if (!diag) return;
			auto put = [&](std::initializer_list<
				idni::diagnostics::attr_in> a)
			{
				if (error) diag->error(c, msg, a);
				else diag->warning(msg, a);
			};
			const std::string_view path = u ? std::string_view(u->name)
				: std::string_view{};
			if (!path.empty() && last) put({ first,
				{ label::path, path }, { label::line, line },
				{ label::col, col }, *last });
			else if (!path.empty()) put({ first,
				{ label::path, path }, { label::line, line },
				{ label::col, col } });
			else if (last) put({ first, { label::line, line },
				{ label::col, col }, *last });
			else put({ first, { label::line, line },
				{ label::col, col } });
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
			source_ = p.points;
			set_escape(p.escape);
		}
		bool is_root() const { return unit_ == root_unit_; }
		/// Add the statements of part @p at to @p out, and each used file
		/// at the place of its directive, depth first.
		void expand(std::deque<part>& parts, size_t at,
			std::vector<piece>& out)
		{
			const trv tree = parts[at].tree;
			for (const auto& st : (tree || tgf_parser::statement)()) {
				out.push_back({ at, st });
				for (const auto& d : (st || tgf_parser::directive)()) {
					activate(parts[at]);
					if (!is_file_use(d)) continue;
					auto path = file_use_path(d);
					if (!path) continue;
					auto [line, col] = position(d);
					const source_unit* u = open_import(*path, d);
					if (!u) continue;
					auto po = load_parse_options({
						.start = tgf_parser::start,
						.report_syntax_error = false });
					auto r = tgf_parser::instance().parse(
						u->text.data(), u->text.size(), po);
					if (!r.report().empty() && diag)
						diag->append(std::move(r.report()));
					if (!r.found) {
						if (diag) report_parse_error<char, char32_t>(
							*diag, r.parse_error,
							po.error_verbosity, u->name);
						done_.insert(u->identity);
						continue;
					}
					const tref n = r.get_shaped_tree2();
					parts.push_back({ u, trv(n), r.get_terminals(),
						{ "tgf", idni::escapes::tgf_string,
							idni::escapes::tgf_char },
						tree::geth(n) });
					chain_.back().line = line;
					chain_.back().col = col;
					chain_.push_back({ u });
					expand(parts, parts.size() - 1, out);
					chain_.pop_back();
					done_.insert(u->identity);
				}
			}
		}
		/// Split @p unit into statements and build each one with the escape
		/// profile of the unit. False after a syntax error.
		bool build_presplit(const source_unit& unit,
			idni::diagnostics::result<grammar<C, T>>& R,
			tgf_parser::parse_options po)
		{
			res_ = &R, po_ = po, unit_ = &unit;
			if (chain_.empty()) chain_ = { { &unit } };
			set_escape({ "tgf", idni::escapes::tgf_string,
				idni::escapes::tgf_char });
			auto c = unit.text.data();
			size_t last = 0;
			auto l = unit.text.size();
			bool in_string = false;
			bool in_comment = false;
			bool in_char = false;
			bool in_escape = false;
			struct statement {
				const char* text; size_t size, line, col, offset;
			};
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
			// the whole file has one escape profile, also before its @escape
			for (const auto& st : statements)
				if (std::string_view(st.text, st.size).find("escape")
					!= std::string_view::npos)
						prescan_escape(st.text, st.size, R, po);
			escape_prescanned_ = true;
			for (const auto& st : statements)
				if (parse(st.text, st.size, st.line, R, po, st.col,
					st.offset) == 1 || stop_) return !(stop_ = true);
			return true;
		}
		/// Load the used file @p path of a presplit load at its directive
		/// @p d, and restore the state of the file of the directive.
		void import_presplit(const std::string& path, const trv& d) {
			auto [line, col] = position(d);
			const source_unit* u = open_import(path, d);
			if (!u) return;
			const auto saved_unit = unit_;
			const auto saved_source = source_;
			const auto saved_escape = escape();
			const size_t saved_line = line_base_, saved_col = col_base_;
			chain_.back().line = line;
			chain_.back().col = col;
			chain_.push_back({ u });
			build_presplit(*u, *res_, po_);
			chain_.pop_back();
			if (!stop_) done_.insert(u->identity);
			unit_ = saved_unit, source_ = saved_source;
			set_escape(saved_escape);
			line_base_ = saved_line, col_base_ = saved_col;
		}
		/// The unit of the used file @p path of the directive @p d, or null
		/// after an error, or for a file that this load already holds.
		const source_unit* open_import(const std::string& path,
			const trv& d)
		{
			if (!diag) return nullptr;
			auto [line, col] = position(d);
			const std::string from = unit_ ? unit_->name : std::string{};
			auto failed = [&](const idni::diagnostics::report& why) {
				source_error(*diag, why, path, from,
					std::pair<size_t, size_t>{ line, col });
				return nullptr;
			};
			auto id = ctx_->resolver->identity(path, unit_);
			if (!id.has_value()) return failed(id.report());
			const std::string& identity = id.value();
			for (const auto& l : chain_)
				if (l.unit && l.unit->identity == identity) {
					report_at(unit_, true, code::invalid_argument,
						messages::file_import_cycle, line, col,
						{ label::name, path },
						idni::diagnostics::attr_in{
							label::chain, chain_text(line, col,
								identity) });
					return nullptr;
				}
			if (done_.count(identity)) return nullptr;
			auto text = ctx_->resolver->read(identity);
			if (!text.has_value()) return failed(text.report());
			std::string name = fs::to_utf8(fs::lexically_normal(
				fs::beside(fs::to_path(from), fs::to_path(path))));
			// through a folder link and "..", the name can give another
			// file, so an error then names the file that the load read
			auto named = ctx_->resolver->identity(name, nullptr);
			if (!named.has_value() || named.value() != identity)
				name = identity;
			std::string logical = fs::to_utf8(fs::lexically_normal(
				fs::beside(fs::to_path(unit_->logical),
					fs::to_path(path))));
			// a source bundle keys each text by its logical name
			for (const auto& u : ctx_->units)
				if (u.logical == logical && &u != &ctx_->units.front()) {
					report_at(unit_, true, code::invalid_argument,
						messages::file_import_name_taken, line, col,
						{ label::name, logical },
						idni::diagnostics::attr_in{ label::files,
							u.name + ", " + name });
					return nullptr;
				}
			ctx_->add(std::move(text).value(), name, identity);
			ctx_->units.back().logical = std::move(logical);
			return &ctx_->units.back();
		}
		/// The files of the chain with the place of each import, and the
		/// file @p identity that closes the cycle at @p line and @p col.
		std::string chain_text(size_t line, size_t col,
			const std::string& identity)
		{
			auto name = [](const source_unit* u) {
				return u->name.empty() ? u->identity : u->name;
			};
			std::string r, closing = identity;
			for (size_t i = 0; i != chain_.size(); ++i) {
				const auto& l = chain_[i];
				if (l.unit->identity == identity) closing = name(l.unit);
				const bool last = i + 1 == chain_.size();
				r += name(l.unit) + ":"
					+ std::to_string(last ? line : l.line) + ":"
					+ std::to_string(last ? col : l.col) + " > ";
			}
			return r + closing;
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
		/// True when name is a token type of the @highlight legend.
		static bool is_highlight_token_type(const std::string& name) {
			for (auto& t : highlight_token_types)
				if (t == name) return true;
			return false;
		}
	// ---- directive helpers (relaxed grammar) ----

	// Get the directive name from a directive node.
	std::string dir_name(const trv& t) {
		auto tok = t | tgf_parser::directive_token;
		auto nm = tok | tgf_parser::directive_name;
		if (nm.has_value())
			return dir_arg_text(nm | trv::only_child);
		for (auto& d :
			(tok || tgf_parser::directive_name)())
			return dir_arg_text(d | trv::only_child);
		return {};
	}

	// Extract terminal text from a traverser. Falls back to
	// span-based extraction for leaf nodes (dir_sym, escape_char,
	// etc.) that have no terminal children.
	std::string dir_arg_text(const trv& t) {
		if (!t.has_value()) return {};
		auto txt = t | trv::terminals;
		if (!txt.empty()) return txt;
		return span_text(t);
	}

	// Raw source text under a node's span for subtrees whose terminals are trimmed.
	std::string span_text(const trv& t) {
		if (!t.has_value() || source_.empty()) return {};
		auto& sp = t.value_tree().value.second;
		return sp[0] < sp[1]
			? to_string(std::u32string(
				source_.substr(sp[0], sp[1] - sp[0])))
			: std::string{};
	}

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
		std::string name = dir_name(t);
		if (name.empty() || name != "use") return;
		std::vector<std::pair<std::string, std::string>> aliases;
		auto args = dir_sym_args(t, &aliases);
		// find "char class" or "char classes" and collect everything after
		for (size_t i = 0; i + 1 < args.size(); ++i)
			if (args[i] == "char"
				&& (args[i+1] == "class"
					|| args[i+1] == "classes"))
			{
				for (size_t j = i + 2;
					j < args.size(); ++j)
					if (!args[j].empty())
					    cc_names.push_back(args[j]);
				cc_aliases.insert(cc_aliases.end(),
					aliases.begin(), aliases.end());
				return;
			}
	}

	// A class renamed two times, or listed beside its rename, is an error.
	// The class stays once in cc_names, at its first place.
	void collect_cc_renames() {
		for (const auto& [cc_name, local] : cc_aliases)
			if (!cc_renames.emplace(cc_name, local).second)
				cc_again.insert(cc_name);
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
			if (diag) diag->error(
				idni::diagnostics::code::invalid_argument,
				messages::char_class_listed_again,
				{{ label::name, cc_name }});
			else std::cerr << messages::char_class_listed_again
				<< ": " << cc_name << '\n';
	}

	void directive(const trv& t) {
		std::string name = dir_name(t);
		if (name.empty() || name.size() <= 1) return;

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

	// the pre-pass collects the classes, and a whole-file load expands each
	// used file before the build
	void use_dir(const trv& t) {
		if (!presplit_ || !is_file_use(t)) return;
		if (auto path = file_use_path(t)) import_presplit(*path, t);
	}

	// each @use other than @use char class loads a file, so a bad form gets
	// the error of the file form. "@use char." parses its word as an argument.
	bool is_file_use(const trv& t) {
		if (dir_name(t) != "use") return false;
		auto words = dynamic_cmd_words(t);
		if (!words.empty()) return words.front() != "char";
		for (auto& p : (t || tgf_parser::dir_pair)())
		for (auto& lst : (p || tgf_parser::dir_list)())
		for (auto& a : (lst || tgf_parser::dir_arg)()) {
			const trv v = a | trv::only_child;
			return (v | trv::nonterminal) == tgf_parser::terminal_string
				|| dir_arg_text(v) != "char";
		}
		return true;
	}

	// @use "PATH". takes one nonempty string, decoded as a directive string,
	// not with the @escape of the file
	std::optional<std::string> file_use_path(const trv& t) {
		std::vector<trv> args;
		size_t pairs = 0, lists = 0;
		for (auto& p : (t || tgf_parser::dir_pair)()) {
			++pairs;
			for (auto& lst : (p || tgf_parser::dir_list)()) {
				++lists;
				for (auto& a : (lst || tgf_parser::dir_arg)())
					args.push_back(a);
			}
		}
		const bool one = dynamic_cmd_words(t).empty()
			&& pairs == 1 && lists == 1 && args.size() == 1
			&& (args[0] | trv::only_child | trv::nonterminal)
				== tgf_parser::terminal_string;
		std::string path;
		if (one) path = idni::to_std_string(dynamic_value(args[0]));
		if (path.empty()) {
			auto [line, col] = position(t);
			const std::string v = span_text(t);
			report_at(unit_, true, code::invalid_argument,
				messages::invalid_file_import, line, col,
				{ label::value, v });
			return std::nullopt;
		}
		return path;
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
		edit_list("trim", args);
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
		edit_list("dont-trim-terminals-of", names);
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
			: "trim-children", names);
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
					path += dir_arg_text(s);
				}
				if (!path.empty())
					entries.push_back(std::move(path));
			}
			else {
				auto txt = dir_arg_text(child);
				if (txt != "char" && txt != "class"
					&& txt != "classes")
					entries.push_back(txt);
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
				{ args.begin() + 1, args.end() });
		else edit_list("regular", args);
	}

	void ambiguous_dir(const trv& t) {
		auto args = dir_sym_args(t);
		edit_list("nodisambig-list", args);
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
			head = dir_arg_text(args[0] | trv::only_child);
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

	// value of one dir_arg: a plain sym, or a (possibly escaped) string
	std::basic_string<C> dynamic_value(const trv& t) {
		auto c = t | trv::only_child;
		auto nt = c | trv::nonterminal;
		if (nt == tgf_parser::dir_sym)
			return from_str<C>(dir_arg_text(c));
		if (nt != tgf_parser::terminal_string) return {};
		std::basic_string<C> r{};
		for (auto& ch : (c | trv::children)()) {
			if ((ch | trv::nonterminal) == tgf_parser::unescaped_s)
				r += from_str<C>(dir_arg_text(ch));
			else {
				auto txt = (ch | tgf_parser::escaped_s)
					| trv::terminals;
				// escaped_s children may be span-only
				if ((txt.empty() || txt.size() == 1))
					if (auto st = span_text(ch); !st.empty())
						txt = std::move(st);
				r += unescape(txt, idni::escapes::tgf_string);
			}
		}
		return r;
	}

	// rejoin command syms the sep/'_' ambiguity split apart.
	std::vector<std::string> dynamic_cmd_words(const trv& t) {
		std::vector<std::string> words;
		size_t prev_end = 0;
		bool have_prev = false;
		for (auto& cmd : (t || tgf_parser::directive_cmd)())
		for (auto& s : (cmd || tgf_parser::sym)()) {
			auto txt = dir_arg_text(s);
			auto& sp = s.value_tree().value.second;
			if (have_prev && sp[0] == prev_end + 1
				&& prev_end < source_.size()
				&& (source_[prev_end] == U'_'
					|| source_[prev_end] == U'-'))
			{
				words.back() += static_cast<char>(source_[prev_end]);
				words.back() += txt;
			} else words.push_back(txt);
			prev_end = sp[1];
			have_prev = true;
		}
		return words;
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
			return from_str<C>(
				dir_arg_text(args.front() | trv::only_child));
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
			auto name = from_str<C>(words[words.size() - 2]);
			if (pi < pairs.size()) add_values(name, pairs[pi++]);
			else declare(name);
			for (; pi < pairs.size(); ++pi)
				declare_pair(pairs[pi]);
		} else {
			for (auto& w : words) declare(from_str<C>(w));
			for (auto& args : pairs) declare_pair(args);
		}
	}
		void production(const trv& t) {
			//print_node(std::cout, t.value()) << "\n";
			prods_t sym(nts(dir_arg_text(t | tgf_parser::sym)));
			std::string guard(dir_arg_text(
				t | tgf_parser::production_guard
					| tgf_parser::sym));
			if (guard.size()) {
				sym.back().guard = guard;
				// DBG(std::cout << "sym: (" << sym << ") guard: " << guard << "\n";)
			}
			alternation(sym, t | tgf_parser::alternation);
		}
		void alternation(const prods_t& sym, const trv& t) {
			//print_node(std::cout << "alternation: ", t.value()) << "\n";
			for (auto& c : (t || tgf_parser::conjunction)())
				ps(sym, conjunction(sym, c));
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
		std::basic_string<C> unescape(
			const std::string& s,
			const idni::escapes::profile& p
				= idni::escapes::tgf_string)
		{
			auto dec = decode_escapes<idni::escapes::decoded>(s, p);
			if (!dec.has_value()) {
				if (diag) diag->append(std::move(dec.report()));
				return {};
			}
			return from_str<C>(std::move(dec).value());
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
					{{ label::value, s }, { label::name, escape_name_ }});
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
			const idni::escapes::profile& p)
		{
			if constexpr (std::is_same_v<T, char32_t>) {
				auto dec = decode_escapes<
					idni::escapes::u32decoded>(txt, p);
				if (!dec.has_value()) {
					if (diag) diag->append(std::move(dec.report()));
					return prods_t(std::vector<T>{});
				}
				const std::u32string u = std::move(dec).value();
				return prods_t(std::vector<T>(u.begin(), u.end()));
			} else return prods_t(unescape(txt, p));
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
			return escaped ? escaped_text(txt, char_profile_)
				: raw_text(txt);
		}
		/// The code points of one end of a range. Raw text cannot hold a
		/// surrogate, so only an escape can give one, as a decoder error.
		idni::escapes::u32decoded range_end(const trv& t) {
			auto [txt, escaped] = terminal_char_text(t);
			if (escaped) return decode_escapes<
				idni::escapes::u32decoded>(txt, char_profile_);
			idni::escapes::u32decoded r;
			r.emplace(to_u32string(txt));
			return r;
		}
		/// The line and the column of the start of @p t, both from 1.
		std::pair<size_t, size_t> position(const trv& t) {
			const size_t at = std::min<size_t>(
				t.value_tree().value.second[0], source_.size());
			const text_position p = position_at(
				[this](size_t i) { return source_[i]; }, at);
			// the statement starts at col_base_ of its first line only
			return { line_base_ + p.line,
				p.line == 1 ? col_base_ + p.col : p.col };
		}
		// A range is a class of the stable name, so the same range in two
		// rules is one nonterminal, and the char-classes option keeps it.
		prods_t terminal_range(const trv& t) {
			auto ends = (t || tgf_parser::terminal_char)();
			// the position counts from the source start, so only an
			// error pays for it
			auto error = [&](code c, std::string_view msg,
				const std::string& limit = {})
			{
				if (!diag) return nul;
				const auto [line, col] = position(t);
				const std::string v = span_text(t);
				std::optional<idni::diagnostics::attr_in> lim;
				if (!limit.empty()) lim.emplace(label::limit, limit);
				report_at(unit_, true, c, msg, line, col,
					{ label::value, v }, lim);
				return nul;
			};
			if (ends.size() != 2) return nul;
			auto lo = range_end(ends[0]), hi = range_end(ends[1]);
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
			if (h > char_class_range_limit<T>())
				return error(code::out_of_range,
					messages::char_class_range_too_high,
					detail::code_point_text(
						char_class_range_limit<T>()));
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
			auto flush = [&] {
				if (run.empty()) return;
				r = r + escaped_text(run, string_profile_);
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
					run += txt;
				}
			}
			flush();
			return r;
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
				return terminal_hex(c);
			if (nt == tgf_parser::terminal_range)
				return terminal_range(c);
			prods_t r = nt == tgf_parser::terminal_char
				? terminal_char(c) : terminal_string(c);
			return (t | tgf_parser::icase).has_value() ? icase(r) : r;
		}
		prods_t term(const prods_t& sym, const trv& t) {
			//print_node(std::cout << "term: ", t.value()) << "\n";
			auto x = t | trv::only_child;
			//std::cout << "term: " << (x | trv::nonterminal) << std::endl;
			switch (x | trv::nonterminal) {
			case tgf_parser::sym: {
				auto s = dir_arg_text(x);
				if (s == "null") return nul;
				return prods_t(nts(s));
			}
			case tgf_parser::terminal:       return terminal(x);
			case tgf_parser::group:          return group(sym, x);
			case tgf_parser::optional_group: return optional_group(sym, x);
			case tgf_parser::repeat_group:   return repeat_group(sym, x);
			default: assert(false);
			}
			return {};
		}
		prods_t shorthand_rule(const prods_t& sym, const trv& t) {
			//print_node(std::cout << "shorthand_rule: ", t.value()) << "\n";
			auto f = t | tgf_parser::factor;
			auto s = dir_arg_text(t | tgf_parser::sym);
			auto nt = nts(s);
			ps(nt, factor(sym, f));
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
			case tgf_parser::optional:       return optional(sym, trm);
			case tgf_parser::repeat:         return repeat(sym, trm);
			case tgf_parser::none_or_repeat: return none_or_repeat(sym, trm);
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
			for (auto& f : fs) r = r + factor(sym, f, fs.size() > 1);
			return r;
		}
		/// True when @p t, a concatenation, is one negation of a term
		/// that matches characters.
		bool lone_negation(const trv& t) {
			auto fs = (t || tgf_parser::factor)();
			if (fs.size() != 1) return false;
			auto f = fs[0] | trv::only_child;
			return (f | trv::nonterminal) == tgf_parser::neg
				&& !lookahead_only(f | tgf_parser::term
							| trv::only_child);
		}
		prods_t conjunction(const prods_t& sym,	const trv& t) {
			//print_node(std::cout << "conjunction: ", t.value()) << "\n";
			prods_t r{};
			bool negations_only = true;
			for (auto& c : (t || tgf_parser::concatenation)()) {
				negations_only = negations_only && lone_negation(c);
				r &= concatenation(sym, c);
			}
			// the positive conjunct gives the span the negations check, and
			// the start is known only at the end of the load
			if (negations_only) {
				auto [line, col] = position(t);
				negation_only_places_.push_back({
					sym.to_lit().to_std_string(), line, col,
					unit_ });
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
