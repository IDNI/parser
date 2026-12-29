// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// parser.h includes tgf.h, which needs this header complete, so a first
// include of this header takes parser.h before its own guard.
#include "parser.h"

#ifndef __IDNI__PARSER__TGF_SOURCES_H__
#define __IDNI__PARSER__TGF_SOURCES_H__

#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "tgf_parser.generated.h"
#include "parser_strings.h"
#include "utility/diagnostics.h"
#include "utility/escapes.h"
#include "utility/filesystem.h"
#include "utility/text_position.h"

namespace idni {

/// The texts of a TGF load: its units, the resolvers of the used files and
/// the walk of the used files. It builds no grammar, so a program that only
/// collects the texts links no grammar loader.
template <typename C = char>
struct tgf_sources {
	using tree     = tgf_parser::tree;
	using trv      = tree::traverser;
	using code     = idni::diagnostics::code;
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
		/// the identity of each text by its logical name, the main text
		/// with an empty name
		std::map<std::string, std::string> identities;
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
		/// the texts that a prescan read before their units, by identity
		std::map<std::string, std::basic_string<C>> read_ahead{};
		/// The text of @p identity, so a prescan and the load read it once
		idni::diagnostics::result<std::basic_string<C>> read(
			const std::string& identity)
		{
			auto it = read_ahead.find(identity);
			if (it == read_ahead.end()) return resolver->read(identity);
			auto text = std::move(it->second);
			read_ahead.erase(it);
			return idni::diagnostics::result<std::basic_string<C>>{}
				.with_value(std::move(text));
		}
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
			for (size_t i = 0; i != units.size(); ++i) {
				if (i == 0) b.main = units[i].owned;
				else b.used.emplace(units[i].logical, units[i].owned);
				b.identities.emplace(units[i].logical,
					units[i].identity);
			}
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

	/// The texts of the file @p filename and of its used files, read with the
	/// rules of from_file() and with no grammar build.
	static idni::diagnostics::result<source_bundle> collect_file(
		const std::string& filename)
	{
		idni::diagnostics::result<source_bundle> R;
		load_context ctx{ std::make_unique<file_resolver>() };
		import_walk w;
		w.diag = &R.report();
		auto root = ctx.add_root_file(filename, R.report());
		if (!root) return R;
		const auto po = load_parse_options({ .start = tgf_parser::start,
			.report_syntax_error = false });
		auto pr = tgf_parser::instance().parse(root->text.data(),
			root->text.size(), po);
		if (!pr.report().empty()) R.report().append(std::move(pr.report()));
		if (!pr.found) {
			w.report_syntax(pr.parse_error, po.error_verbosity, root->name);
			return R;
		}
		const tref n = pr.get_shaped_tree2();
		w.ctx_ = &ctx;
		w.unit_ = root;
		w.chain_ = { { root } };
		std::deque<typename import_walk::part> parts;
		parts.push_back({ root, trv(n), pr.get_terminals(),
			{ "tgf", idni::escapes::tgf_string, idni::escapes::tgf_char },
			tree::geth(n) });
		w.expand(parts, 0, [](size_t, const trv&) {},
			[&w](const typename import_walk::part& p) {
				w.unit_ = p.unit;
				w.source_ = p.points;
			});
		if (R.report().has_error()) return R;
		return std::move(R).with_value(ctx.bundle());
	}

	/// The walk of the used files of a load. It reads each @use "PATH"
	/// directive, opens its file with the rules of the load and parses it.
	struct import_walk {
		using label    = idni::parser_strings::label;
		using messages = idni::parser_strings::messages;
		idni::diagnostics::report* diag = nullptr;
		// the code points of the parsed text, so a span indexes them
		std::u32string_view source_;
		/// the loaded text of the build, which outlives the builder
		const source_unit* unit_ = nullptr;
		load_context* ctx_ = nullptr;
		/// each file of the chain of imports and the place of its import
		struct link { const source_unit* unit; size_t line = 0, col = 0; };
		std::vector<link> chain_{};
		/// the identity and the prefix of each file use that loaded to
		/// its end
		std::set<std::string> done_{};
		/// the with list of the first use of each key of done_. An outer
		/// list can rename a name of this list, so again_ checks the rest.
		std::map<std::string, std::map<std::string, std::string>> with_of_{};
		/// the scope of the first use of each key of done_
		std::map<std::string, size_t> first_scope_{};
		/// A second use of a copy with the same with list as the first use,
		/// at its place. The builder compares the names of the copy.
		struct use_again {
			std::string identity, path;
			size_t first = 0, scope = 0;
			const source_unit* unit = nullptr;
			size_t line = 0, col = 0;
		};
		std::vector<use_again> again_{};
		/// one name of the with list of a used file, at its place
		struct with_entry {
			std::string from, to;
			const source_unit* unit = nullptr;
			size_t line = 0, col = 0;
			bool used = false, reported = false;
		};
		/// The names of a used file in the file that uses it. A use with no
		/// prefix keeps the names of its file.
		struct use_scope {
			size_t parent = 0;
			std::string prefix{};
			/// the index in with_entries_ of each name of the with list
			std::map<std::string, size_t> with{};
			bool loaded = false;
			/// the place of the use, for a head that another file gave
			const source_unit* unit = nullptr;
			size_t line = 0, col = 0;
			bool reported = false;
		};
		/// The innermost prefixed scope that named a rule, and the index
		/// plus one of its with entry that gave the name, or 0
		using name_origin = std::pair<size_t, size_t>;
		/// @use "PATH" as PREFIX with RULE as NAME, ...
		struct use_form {
			std::string path, prefix;
			std::vector<with_entry> with{};
		};
		/// the root scope is the first
		std::vector<use_scope> scopes_{ use_scope{} };
		std::vector<with_entry> with_entries_{};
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
			size_t scope = 0;
		};
		// the line and the column of the parsed text in its file, from 0
		size_t line_base_ = 0, col_base_ = 0;
		void report_syntax(const typename parser<char, char32_t>::error& e,
			typename parser<char, char32_t>::error::info_lvl verbosity,
			std::string_view path)
		{
			if (diag)
				report_parse_error<char, char32_t>(*diag, e, verbosity, path);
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
		/// Report the decoder error @p why at the place of @p at. Only the
		/// loc and the profile name of the decoder go to the error, so it
		/// holds no byte of the text.
		void report_decode(const idni::diagnostics::report& why,
			const trv& at)
		{
			if (!diag) return;
			auto [line, col] = position(at);
			const idni::diagnostics::attr_in loc{ label::loc,
				why.error_attr(label::loc).value_or(0) };
			if (auto name = why.error_text_attr(label::name))
				report_at(unit_, true, why.first_error_code(),
					why.first_error_message(), line, col, loc,
					idni::diagnostics::attr_in{ label::name, *name });
			else report_at(unit_, true, why.first_error_code(),
				why.first_error_message(), line, col, loc);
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
		// Raw source text under a node's span for subtrees whose terminals
		// are trimmed.
		std::string span_text(const trv& t) {
			if (!t.has_value() || source_.empty()) return {};
			auto& sp = t.value_tree().value.second;
			return sp[0] < sp[1]
				? to_string(std::u32string(
					source_.substr(sp[0], sp[1] - sp[0])))
				: std::string{};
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
		// value of one dir_arg: a plain sym, or a (possibly escaped) string
		std::basic_string<C> dynamic_value(const trv& t) {
			auto c = t | trv::only_child;
			auto nt = c | trv::nonterminal;
			if (nt == tgf_parser::dir_sym)
				return from_str<C>(dir_arg_text(c));
			if (nt != tgf_parser::terminal_string) return {};
			return string_value(c);
		}
		/// the decoded text of the terminal_string @p c
		std::basic_string<C> string_value(const trv& c) {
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
					auto part = directive_unescape(txt, ch);
					// a bad escape gives no value, so no later error
					// holds a part of the text
					if (!part) return {};
					r += *part;
				}
			}
			return r;
		}
		// each @use other than @use char class loads a file, so a bad form
		// gets the error of the file form. "@use char." parses its word as
		// an argument.
		bool is_file_use(const trv& t) {
			if (dir_name(t) != "use") return false;
			auto words = dynamic_cmd_words(t);
			if (!words.empty()) return words.front() != "char";
			for (auto& p : (t || tgf_parser::dir_pair)())
			for (auto& lst : (p || tgf_parser::dir_list)())
			for (auto& a : (lst || tgf_parser::dir_arg)()) {
				const trv v = a | trv::only_child;
				return (v | trv::nonterminal)
						== tgf_parser::terminal_string
					|| dir_arg_text(v) != "char";
			}
			return true;
		}
		// @use "PATH". takes one nonempty string, decoded as a directive
		// string, not with the @escape of the file. A prefix comes before
		// the with list, and a with list needs a prefix.
		std::optional<use_form> file_use_form(const trv& t) {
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
			bool ok = dynamic_cmd_words(t).empty() && pairs == 1
				&& lists == 1 && !args.empty();
			use_form f;
			const trv first = ok ? args[0] | trv::only_child : trv{};
			const auto kind = ok ? first | trv::nonterminal : 0;
			std::vector<trv> aliases;
			if (kind == tgf_parser::terminal_string) {
				ok = args.size() == 1;
				f.path = idni::to_std_string(string_value(first));
			} else if (kind == tgf_parser::use_file) {
				f.path = idni::to_std_string(string_value(
					first | tgf_parser::terminal_string));
				std::vector<size_t> parts;
				for (auto& c : (first | trv::children)()) {
					const auto nt = c | trv::nonterminal;
					if (nt == tgf_parser::use_as)
						f.prefix = dir_arg_text(
							c | tgf_parser::dir_sym);
					else if (nt == tgf_parser::use_with)
						aliases.push_back(c | tgf_parser::dir_alias);
					else continue;
					parts.push_back(nt);
				}
				ok = parts == std::vector<size_t>{ tgf_parser::use_as }
					|| parts == std::vector<size_t>{
						tgf_parser::use_as, tgf_parser::use_with };
				for (size_t i = 1; ok && i != args.size(); ++i) {
					const trv a = args[i] | trv::only_child;
					ok = !aliases.empty() && (a | trv::nonterminal)
						== tgf_parser::dir_alias;
					aliases.push_back(a);
				}
			} else ok = false;
			std::set<std::string> froms;
			auto plain = [](const std::string& s) {
				return !s.empty() && s.find('*') == std::string::npos
					&& s.find("::") == std::string::npos;
			};
			ok = ok && (f.prefix.empty() || plain(f.prefix));
			for (size_t i = 0; ok && i != aliases.size(); ++i) {
				auto syms = (aliases[i] || tgf_parser::dir_sym)();
				ok = syms.size() == 2;
				if (!ok) break;
				auto [line, col] = position(aliases[i]);
				f.with.push_back({ dir_arg_text(syms[0]),
					dir_arg_text(syms[1]), unit_, line, col });
				ok = plain(f.with.back().from) && plain(f.with.back().to)
					&& froms.insert(f.with.back().from).second;
			}
			if (!ok || f.path.empty()) {
				auto [line, col] = position(t);
				report_at(unit_, true, code::invalid_argument,
					messages::invalid_file_import, line, col,
					{ label::value, span_text(t) });
				return std::nullopt;
			}
			return f;
		}
		/// A new scope for the use @p f at @p line and @p col in the file
		/// of the scope @p parent
		size_t new_scope(size_t parent, use_form f, size_t line,
			size_t col)
		{
			use_scope s{ .parent = parent, .prefix = std::move(f.prefix),
				.unit = unit_, .line = line, .col = col };
			for (auto& e : f.with) {
				s.with.emplace(e.from, with_entries_.size());
				with_entries_.push_back(std::move(e));
			}
			scopes_.push_back(std::move(s));
			return scopes_.size() - 1;
		}
		/// The prefixes of the scope @p s, so the same file with the same
		/// prefix loads one time
		std::string scope_prefixes(size_t s) const {
			std::string r;
			for (; s != 0; s = scopes_[s].parent)
				if (!scopes_[s].prefix.empty())
					r = scopes_[s].prefix + "::" + r;
			return r;
		}
		std::string done_key(const source_unit* u, size_t s) const {
			return u->identity + '\n' + scope_prefixes(s);
		}
		/// The name in the root grammar of the rule @p n of the scope @p s.
		/// @p origin gets the innermost step, as an outer list can join
		/// two inner names. Only a rule head marks its entry as used.
		std::string scoped_name(size_t s, std::string n, bool head,
			name_origin* origin = nullptr)
		{
			if (origin) *origin = {};
			bool inner = true;
			for (; s != 0; s = scopes_[s].parent) {
				const auto& sc = scopes_[s];
				if (sc.prefix.empty()) continue;
				size_t entry = 0;
				if (auto it = sc.with.find(n); it != sc.with.end()) {
					auto& e = with_entries_[it->second];
					if (head) e.used = true;
					entry = it->second + 1;
					n = e.to;
				} else n = sc.prefix + "::" + n;
				if (origin && inner) *origin = { s, entry };
				inner = false;
			}
			return n;
		}
		/// Report each name of the with list of the scope @p s, and of the
		/// scopes below it, that named no rule of its file
		void report_unused_with(size_t s) {
			if (!diag) return;
			for (size_t i = s; i != scopes_.size(); ++i) {
				if (!scopes_[i].loaded || (i != s
					&& !scope_below(i, s))) continue;
				for (const auto& [from, at] : scopes_[i].with) {
					auto& e = with_entries_[at];
					if (e.used || e.reported) continue;
					e.reported = true;
					report_at(e.unit, true, code::invalid_argument,
						messages::use_with_no_rule, e.line, e.col,
						{ label::name, e.from });
				}
			}
		}
		bool scope_below(size_t s, size_t top) const {
			for (; s != 0; s = scopes_[s].parent)
				if (s == top) return true;
			return top == 0;
		}
		/// The unit of the used file @p path of the directive @p d with the
		/// scope @p scope, or null after an error, or for a file that this
		/// load already holds with the same prefixes.
		const source_unit* open_import(const std::string& path,
			const trv& d, size_t scope)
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
			const std::string key = identity + '\n' + scope_prefixes(scope);
			std::map<std::string, std::string> with;
			for (const auto& [from, at] : scopes_[scope].with)
				with.emplace(from, with_entries_[at].to);
			// The first use names the rules of the copy, and a presplit
			// load builds them at once, so a later list cannot rename them.
			if (done_.count(key)) {
				if (with_of_[key] != with) report_at(unit_, true,
					code::invalid_argument, messages::use_with_again,
					line, col, { label::name, path });
				else again_.push_back({ identity, path, first_scope_[key],
					scope, unit_, line, col });
				return nullptr;
			}
			with_of_.emplace(key, std::move(with));
			first_scope_.emplace(key, scope);
			// a file with another prefix gives a second copy of its rules
			for (const auto& u : ctx_->units)
				if (u.identity == identity && &u != &ctx_->units.front())
					return &u;
			auto text = ctx_->read(identity);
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
		/// Give each statement of part @p at to @p statement, and walk each
		/// used file at its directive, depth first, after @p activate.
		template <typename Statement, typename Activate>
		void expand(std::deque<part>& parts, size_t at,
			Statement&& statement, Activate&& activate)
		{
			const trv tree = parts[at].tree;
			for (const auto& st : (tree || tgf_parser::statement)()) {
				statement(at, st);
				for (const auto& d : (st || tgf_parser::directive)()) {
					activate(parts[at]);
					if (!is_file_use(d)) continue;
					auto form = file_use_form(d);
					if (!form) continue;
					auto [line, col] = position(d);
					const std::string path = form->path;
					const size_t sc = new_scope(parts[at].scope,
						std::move(*form), line, col);
					const source_unit* u = open_import(path, d, sc);
					if (!u) continue;
					const std::string done = done_key(u, sc);
					auto po = load_parse_options({
						.start = tgf_parser::start,
						.report_syntax_error = false });
					auto r = tgf_parser::instance().parse(
						u->text.data(), u->text.size(), po);
					if (!r.report().empty() && diag)
						diag->append(std::move(r.report()));
					if (!r.found) {
						report_syntax(r.parse_error, po.error_verbosity,
							u->name);
						done_.insert(done);
						continue;
					}
					const tref n = r.get_shaped_tree2();
					parts.push_back({ u, trv(n), r.get_terminals(),
						{ "tgf", idni::escapes::tgf_string,
							idni::escapes::tgf_char },
						tree::geth(n), sc });
					scopes_[sc].loaded = true;
					chain_.back().line = line;
					chain_.back().col = col;
					chain_.push_back({ u });
					expand(parts, parts.size() - 1, statement, activate);
					chain_.pop_back();
					done_.insert(done);
				}
			}
		}
		// a directive string has no @escape of its file
		std::optional<std::basic_string<C>> directive_unescape(
			const std::string& s, const trv& at)
		{
			auto dec = idni::escapes::decode(s, idni::escapes::tgf_string);
			if (!dec.has_value()) {
				report_decode(dec.report(), at);
				return std::nullopt;
			}
			return from_str<C>(std::move(dec).value());
		}
	};
};

} // idni namespace

#if !defined(TAU_PARSER_BUILD_HEADER_ONLY) && !defined(TAU_PARSER_NO_TGF)
// its own object, so a client that collects texts links no grammar loader
extern template struct idni::tgf_sources<char>;
#endif

#endif // __IDNI__PARSER__TGF_SOURCES_H__
