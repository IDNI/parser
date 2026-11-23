// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <fstream>
#include <map>
#include <numeric>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string_view>
#include <tuple>

#include "build_stamp.h"
#include "parser.h"
#include "parser_gen.h"
#include "parser_strings.h"
#include "parser_term_color_macros.h"
#include "recoders.h"
#include "syntax_highlighting.h"
#include "format/tgf/tgf.h"
#include "tgf_cli.h"
#ifdef TAU_PARSER_BUILD_SERVE
#include "tgf_serve.h"
#include "tgf_connect.h"
#endif
#include "utility/filesystem.h"
#include "utility/repl_run.h"
#include "utility/win_args.h"
#include "format/tgf.test/tgf_test.h"
#ifndef DEBUG
#include "utility/devhelpers.h"
#endif
#include "defs.h"
#include "format/json/json.h"
#include "format/ast.json/ast_json.h"

namespace idni {

using namespace std;
using tp = tgf_protocol;

using tt = tgf_repl_parser::tree::traverser;
using jt = format::json::tree;

static tref range_value(const std::array<size_t, 2>& range) {
	return jt::build_array({
		jt::build_number(static_cast<double>(range[0])),
		jt::build_number(static_cast<double>(range[1])) });
}

// bintree<pnode>::M() and its hit/miss/geth counters are shared by grammar
// loading, the target parse and post-parse tree shaping, which all run on
// this thread, so they are read here once, not in per-parse counters.
static void print_bintree_process_totals() {
	using tree_t = tgf_repl_evaluator::parser_type::tree;
	const auto st = tree_t::store_stats();
	cout << "bintree lookups (whole process): get hits: "
		<< tree_t::get_hits() << ", get misses: "
		<< tree_t::get_misses() << ", geth calls: "
		<< tree_t::geth_calls() << "\n";
	cout << "bintree M() entries: " << st.entries
		<< ", buckets: " << st.buckets
		<< ", load factor: " << st.load_factor << "\n";
	cout << "bintree M() chunks: " << st.chunks
		<< ", capacity: " << st.capacity
		<< ", free: " << st.free << "\n";
	size_t distinct_hashes = 0, largest_group_size = 0;
	std::array<size_t, 5> top_group_sizes{}, top_group_triples{};
	size_t distinct_values = 0, distinct_child_pairs = 0, leaf_count = 0;
	size_t stale_hash_count = 0, largest_group_stale_count = 0;
	std::uint64_t largest_group_hash = 0;
	tree_t::hash_group_stats(distinct_hashes, largest_group_size,
		top_group_sizes, top_group_triples, distinct_values,
		distinct_child_pairs, leaf_count,
		stale_hash_count, largest_group_hash,
		largest_group_stale_count);
	cout << "bintree M() hash groups: distinct hashes: " << distinct_hashes
		<< ", largest group size: " << largest_group_size << "\n";
	cout << "bintree M() top 5 hash groups (size/distinct (value,l,r) triples):";
	for (size_t i = 0; i != 5; ++i)
		cout << " [" << top_group_sizes[i] << "/"
			<< top_group_triples[i] << "]";
	cout << "\n";
	cout << "bintree M() largest hash group: distinct values: "
		<< distinct_values << ", distinct child pairs: "
		<< distinct_child_pairs << ", leaf count: " << leaf_count
		<< "\n";
	cout << "bintree M() stale hash check: stale_hash_count (whole map): "
		<< stale_hash_count << ", largest_group_hash: "
		<< largest_group_hash << ", largest_group_stale_count: "
		<< largest_group_stale_count << "\n";
}

// The same bintree counters as print_bintree_process_totals(), as JSON
// numbers for the --json data under bintree_totals.
static tref bintree_process_totals_value() {
	using tree_t = tgf_repl_evaluator::parser_type::tree;
	const auto st = tree_t::store_stats();
	size_t distinct_hashes = 0, largest_group_size = 0;
	std::array<size_t, 5> top_group_sizes{}, top_group_triples{};
	size_t distinct_values = 0, distinct_child_pairs = 0, leaf_count = 0;
	size_t stale_hash_count = 0, largest_group_stale_count = 0;
	std::uint64_t largest_group_hash = 0;
	tree_t::hash_group_stats(distinct_hashes, largest_group_size,
		top_group_sizes, top_group_triples, distinct_values,
		distinct_child_pairs, leaf_count,
		stale_hash_count, largest_group_hash,
		largest_group_stale_count);
	auto n = [](size_t x) { return jt::build_number(
		static_cast<double>(x)); };
	// A 64-bit hash exceeds the exact JSON number range, so it is text.
	auto h = [](std::uint64_t x) {
		return jt::build_string(std::to_string(x)); };
	trefs top_groups;
	for (size_t i = 0; i != 5; ++i)
		top_groups.push_back(jt::build_object({
			jt::build_pair("size", n(top_group_sizes[i])),
			jt::build_pair("triples", n(top_group_triples[i])) }));
	return jt::build_object({
		jt::build_pair("get_hits", n(tree_t::get_hits())),
		jt::build_pair("get_misses", n(tree_t::get_misses())),
		jt::build_pair("geth_calls", n(tree_t::geth_calls())),
		jt::build_pair("entries", n(st.entries)),
		jt::build_pair("buckets", n(st.buckets)),
		jt::build_pair("load_factor", jt::build_number(st.load_factor)),
		jt::build_pair("chunks", n(st.chunks)),
		jt::build_pair("capacity", n(st.capacity)),
		jt::build_pair("free", n(st.free)),
		jt::build_pair("distinct_hashes", n(distinct_hashes)),
		jt::build_pair("largest_group_size", n(largest_group_size)),
		jt::build_pair("distinct_values", n(distinct_values)),
		jt::build_pair("distinct_child_pairs",
			n(distinct_child_pairs)),
		jt::build_pair("leaf_count", n(leaf_count)),
		jt::build_pair("stale_hash_count", n(stale_hash_count)),
		jt::build_pair("largest_group_hash", h(largest_group_hash)),
		jt::build_pair("largest_group_stale_count",
			n(largest_group_stale_count)),
		jt::build_pair("top_hash_groups",
			jt::build_array(top_groups)) });
}

const std::string& tgf_repl_evaluator::filename() const noexcept {
	return tgf_filename;
}

const std::string& tgf_repl_evaluator::source() const noexcept {
	return grammar_source;
}

std::string tgf_repl_evaluator::grammar_text() const {
	if (!grammar_loaded) return {};
	return grammar_source;
}

const tgf_repl_evaluator::source_map&
tgf_repl_evaluator::grammar_sources() const noexcept {
	return used_sources;
}

const tgf_repl_evaluator::identity_map&
tgf_repl_evaluator::grammar_identities() const noexcept {
	return source_identities;
}

void tgf_repl_evaluator::make_grammar_source_backed() {
	// A built-in grammar cannot reload; a grammar that already came from
	// text needs no change.
	if (!grammar_loaded || fixed_grammar || grammar_from_source) return;
	grammar_from_source = true;
}

bool tgf_repl_evaluator::load_file_source(const std::string& filename) {
	auto text = fs::read(fs::to_path(filename));
	if (!text.has_value()) {
		report.append(text.report());
		return false;
	}
	return load_source(filename, text.value());
}

std::string tgf_repl_evaluator::start_symbol() const {
	if (!has_grammar()) return {};
	auto start = idni::options().get_text("start");
	return start.has_value() ? start.value() : std::string();
}

bool tgf_repl_evaluator::has_fixed_grammar() const noexcept {
	return fixed_grammar;
}

bool tgf_repl_evaluator::require_grammar() {
	if (grammar_loaded) return true;
	report.error(diagnostics::code::no_grammar,
		parser_strings::messages::no_grammar_loaded);
	return false;
}

void tgf_repl_evaluator::report_negation_cycles() {
	if (grammar_loaded) report.append(g().negation_cycles());
}

bool tgf_repl_evaluator::has_negation_cycle_error() const {
	return grammar_loaded && g().negation_cycles().has_error();
}

bool tgf_repl_evaluator::paths_allowed() {
	if (!opt.no_server_paths) return true;
	report.error(diagnostics::code::server_path,
		parser_strings::messages::server_path_forbidden);
	return false;
}

void tgf_repl_evaluator::begin_server_session(const std::string& id) {
	session_id = id;
	opt.no_server_paths = true;
	opt.json = true;
	opt.colors = false;
	set_colors();
}

bool tgf_repl_evaluator::load_file(const std::string& filename) {
	return adopt_grammar(filename, {}, {}, false);
}

bool tgf_repl_evaluator::load_source(const std::string& name,
	const std::string& text, source_map sources)
{
	return adopt_grammar(name, text, std::move(sources), true);
}

// The texts stay, so a session and a source-backed reload use the bytes of
// this load. A file-backed reload reads the files again.
bool tgf_repl_evaluator::adopt_grammar(const std::string& name,
	std::string text, source_map sources, bool from_source)
{
	using loader = tgf<char_type, terminal_type>;
	auto next_nts = make_unique<nonterminals_type>();
	const bool measure = idni::options().get<bool>("measure");
	typename loader::source_bundle read;
	auto gr = from_source
		? loader::from_string(*next_nts, text, sources, measure)
		: loader::from_file(*next_nts, name, measure, &read);
	if (!from_source) {
		text = std::move(read.main);
		sources = std::move(read.used);
	}
	if (!gr.has_value()) {
		report.append(std::move(gr).report());
		return false;
	}
	auto next_grammar = make_unique<grammar_type>(std::move(gr).value());
	auto next_parser = make_unique<parser_type>(*next_grammar,
		default_parser_options<char_type, terminal_type>());
	report.append(std::move(gr).report());

	// the unbind of the old parser and grammar reads the old nonterminals
	owned_p             = std::move(next_parser);
	owned_g             = std::move(next_grammar);
	owned_nts           = std::move(next_nts);
	p_                  = owned_p.get();
	bind_grammar_options();
	report.append(p().bind_options().report());
	write_argv_values();
	tgf_filename        = name;
	grammar_source      = std::move(text);
	used_sources        = std::move(sources);
	source_identities   = from_source ? identity_map{}
		: std::move(read.identities);
	grammar_from_source = from_source;
	grammar_loaded      = true;
	// the first load comes before argv, so run_tool reports its cycles
	if (argv_written) report_negation_cycles();
	return true;
}

std::string tgf_repl_evaluator::nt_name(size_t id) const {
	return g().nt(id).to_std_string();
}

void tgf_repl_evaluator::bind_grammar_options() {
	// the old grammar left its values in the repository when it unbound
	idni::options().reset("grammar");
	report.append(g().bind_options().report());
}

// A load resets only the owner grammar, so the load rules keep each value.
void tgf_repl_evaluator::write_argv_values() {
	auto& opts = idni::options();
	for (const auto& [name, v] : argv_values)
		if (auto spec = opts.find(name); spec && spec->owner == "grammar")
			report.append(opts.set(name, v).report());
}

void tgf_repl_evaluator::set_argv_values(
	std::vector<std::pair<std::string, option_value>> values)
{
	argv_values = std::move(values);
	argv_written = true;
}

void tgf_repl_evaluator::set_grammar_option(std::string_view name,
	idni::option_value v)
{
	report.append(idni::options().set(name, std::move(v)).report());
}

void tgf_repl_evaluator::bind_repl_options() {
	auto& opts = idni::options();
	auto declared = opts.declare(tgf_repl_option_set());
	const bool ok = !declared.has_error();
	report.append(declared.report());
	if (!ok) return;
	repl_options_bound = true;
	// a constructor input is the initial value, so no value that an
	// evaluator before this one left in the repository reaches the field
	for (const auto& owner : { "repl", "ui", "cli" }) opts.reset(owner);
	auto bind = [&](auto r) { report.append(r.report()); };
	bind(opts.bind("print-terminals", opt.print_terminals));
	bind(opts.bind("status", opt.status));
	bind(opts.bind("print-ambiguity", opt.print_ambiguity));
	bind(opts.bind("print-graphs", opt.print_graphs));
	bind(opts.bind("print-tml-rules", opt.tml_rules));
	bind(opts.bind("print-tml-facts", opt.tml_facts));
	bind(opts.bind("print-input", opt.print_input));
	auto colors = [this] { set_colors(); };
	bind(opts.bind("colors", opt.colors, colors));
	bind(opts.bind("json", opt.json, colors));
	bind(opts.bind("stop-on-error", opt.stop_on_error));
}

void tgf_repl_evaluator::reset_parse_options() {
	auto& opts = idni::options();
	report.append(opts.declare(parser_option_set()).report());
	// a load keeps the parse options, a new evaluator starts from the
	// defaults
	opts.reset("parse");
}

void tgf_repl_evaluator::reset_load_options() {
	auto& opts = idni::options();
	report.append(opts.declare(grammar_option_set()).report());
	// a load keeps the load rules, a new evaluator starts from the defaults
	opts.reset("load");
}

tref tgf_repl_evaluator::parsed(parser_type::result& res) {
	text_tree_.reset();
	if (!res.good() || !res.found) {
		report.append(std::move(res.report()));
		return jt::build_object({});
	}
	using c_t = parser_type::char_type;
	using t_t = parser_type::terminal_type;
	trefs v;
	if (opt.print_input) v.push_back(jt::build_pair(tp::input,
		jt::build_string(res.get_input())));
	if (opt.print_ambiguity) {
		trefs nodes;
		const auto ambiguous = res.sorted_ambiguous_nodes();
		using pnode = parser_type::pnode;
		// the forest path keeps the alternatives of a nested __AMB__ in the
		// hash order, which changes with the hash function
		const auto& amb = res.ambiguity_literal();
		auto member = [&amb](tref m) -> const pnode& {
			const auto& t = tree::get(m);
			return t.value.first == amb ? tree::get(t.first()).value
				: t.value;
		};
		auto same = [](const pnode& x) -> const pnode& { return x; };
		auto in_content_order = [&](tref n) -> tref {
			const auto& t = tree::get(n);
			if (t.value.first != amb) return n;
			trefs alts;
			std::vector<std::vector<pnode>> packs;
			for (tref a : t.children()) {
				alts.push_back(a);
				packs.emplace_back();
				for (tref m : tree::get(a).children())
					packs.back().push_back(member(m));
			}
			std::vector<size_t> order(alts.size());
			std::iota(order.begin(), order.end(), 0);
			std::stable_sort(order.begin(), order.end(),
				[&](size_t i, size_t j) {
					return pnode::pack_content_less(
						packs[i], packs[j], same);
				});
			trefs sorted;
			for (size_t i : order) sorted.push_back(alts[i]);
			return tree::get(t.value, sorted);
		};
		std::unordered_set<pnode> wanted;
		for (const auto& [n, alts] : ambiguous)
			for (const auto& ns : alts)
				for (const auto& child : ns)
					wanted.insert(pnode(child));
		auto trees = res.get_trees2(wanted);
		if (amb.nt()) for (auto& [n, t] : trees)
			t = post_order<pnode>(t).apply_unique(in_content_order);
		// a subtree of many children is converted once
		format::ast_json::node_tree_map<tree> converted;
		for (const auto& [n, alts] : ambiguous) {
			trefs alts_arr;
			for (const auto& ns : alts) {
				trefs children;
				for (const auto& child : ns)
					if (auto t = trees.find(pnode(child));
							t != trees.end())
						children.push_back(format::ast_json::
							node_to_tree<tree>(t->second,
								converted));
				alts_arr.push_back(jt::build_object({
					jt::build_pair(tp::children,
						jt::build_array(children)) }));
			}
			nodes.push_back(jt::build_object({
				jt::build_pair(tp::symbol, jt::build_string(
					n.first.to_std_string())),
				jt::build_pair(tp::id, jt::build_number(
					static_cast<double>(n.first.n()))),
				jt::build_pair(tp::range,
					range_value(n.second)),
				jt::build_pair(tp::alternatives,
					jt::build_array(alts_arr)) }));
		}
		v.push_back(jt::build_pair(tp::ambiguous, jt::build_object({
			// the decimal of a size_t is canonical, so no error
			jt::build_pair(tp::trees, jt::build_integer(
				std::to_string(res.count_trees())).value()),
			jt::build_pair(tp::nodes, jt::build_array(nodes)) })));
	}
	if (opt.print_terminals) v.push_back(jt::build_pair(tp::terminals,
		jt::build_string(to_std_string(res.get_terminals()))));
	if (opt.tml_rules) {
		stringstream ss;
		auto cb_next_g = [&res, &ss](parser_type::pgraph& g) {
			res.inline_grammar_transformations(g);
			to_tml_rules<c_t, t_t, parser_type::pgraph>(
				ss << "TML rules:\n", g), ss << "\n";
			return true;
		};
		// a parse of a bintree builds its forest on demand, so only here
		auto f = res.get_forest();
		f->extract_graphs(f->root(), cb_next_g);
		v.push_back(jt::build_pair(tp::tml_rules,
			jt::build_string(ss.str())));
	}
	if (opt.tml_facts) {
		stringstream ss;
		to_tml_facts<c_t, t_t>(ss << "TML facts:\n", res);
		v.push_back(jt::build_pair(tp::tml_facts,
			jt::build_string(ss.str())));
	}
	if (opt.print_graphs) {
		const tref t = res.get_shaped_tree2(shaping());
		if (tree_as_text_) text_tree_ = tree::geth(t);
		else v.push_back(jt::build_pair(tp::tree,
			format::ast_json::node_to_tree<tree>(t)));
	}
	report.append(std::move(res.report()));
	return jt::build_object(v);
}

// The order and the lines of render_data_tree on the AST JSON tree of
// node_to_tree, which skips a null child.
void tgf_repl_evaluator::render_parse_tree(std::ostream& os) const {
	// a handle of a null tree is not empty
	if (!text_tree_ || text_tree_->get() == nullptr) {
		text_tree_.reset();
		return;
	}
	os << "parsed graph:\n";
	std::vector<std::pair<tref, size_t>> todo{ { text_tree_->get(), 1 } };
	while (!todo.empty()) {
		const auto [n, l] = todo.back();
		todo.pop_back();
		const auto& t = tree::get(n);
		const auto& lit = t.value.first;
		const auto& [from, to] = t.value.second;
		const auto b = static_cast<long long>(from);
		const auto e = static_cast<long long>(to);
		if (lit.nt()) render_tree_line(os, TC, l, lit.to_std_string(),
			static_cast<long long>(lit.n()), b, e);
		else render_tree_line(os, TC, l,
			terminal_label(to_std_string(lit.t())), std::nullopt, b, e);
		if (!lit.nt()) continue;
		const size_t first = todo.size();
		for (tref c : t.children())
			if (!tree::get(c).value.first.is_null())
				todo.emplace_back(c, l + 1);
		std::reverse(todo.begin() + static_cast<std::ptrdiff_t>(first),
			todo.end());
	}
	text_tree_.reset();
}

tref tgf_repl_evaluator::parse(const char* input, size_t size) {
	if (!require_grammar()) return jt::build_object({});
	if (!good()) return jt::build_object({});
	auto res = p().parse(input, size, build_parse_options());
	return parsed(res);
}

tref tgf_repl_evaluator::parse(std::istream& instream) {
	if (!require_grammar()) return jt::build_object({});
	if (!good()) return jt::build_object({});
	auto res = p().parse(instream, build_parse_options());
	return parsed(res);
}

tref tgf_repl_evaluator::parse(const std::string& infile) {
	if (!require_grammar()) return jt::build_object({});
	if (!good()) return jt::build_object({});
	auto res = p().parse(infile, build_parse_options());
	return parsed(res);
}

// parsed() reads the tree of the build through this same object, so a
// build that shapes the tree gives it at once.
const shaping_options& tgf_repl_evaluator::shaping() const {
	return g().opt().shaping;
}

// The build shapes the tree when no output reads the raw tree. A grammar
// that disambiguates each node makes no __AMB__ node, so the ambiguity
// print reads the same from the shaped tree.
tgf_repl_evaluator::parser_type::parse_options
	tgf_repl_evaluator::build_parse_options() const
{
	auto po = p().default_parse_options();
	const auto& go = g().opt();
	if (po.build_shaping == nullptr
		&& !idni::options().given("build-shaping")
		&& !opt.tml_rules && !opt.tml_facts
		&& go.auto_disambiguate && go.nodisambig_list.empty())
		po.build_shaping = &go.shaping;
	return po;
}

std::string tgf_repl_evaluator::production_string(size_t p) const {
	std::string s = g()(p).to_std_string();
	s += " =>";
	size_t j = 0;
	for (const auto& c : g()[p]) {
		if (j++ != 0) s += " &";
		if (c.neg) s += " ~(";
		const char* look = lookaround_op(c.la);
		for (const auto& l : c) {
			s += " ";
			s += look, look = "";
			if (l.nt() && g().is_lookahead_fn(l.n()))
				s += g().lookaround_form(l.n());
			else if (l.nt() && g().is_icase_literal(l.n()))
				s += g().icase_form(l.n());
			else if (l.nt()) s += l.to_std_string();
			else if (l.is_null()) s += "null";
			else s += l.to_std_string();
		}
		if (c.neg) s += " )";
	}
	s += ".";
	if (g().has_negation_prefix(p)) s += "\t# prefix test";
	if (g().has_suffix_test(p)) s += "\t# suffix test";
	return s;
}

tref tgf_repl_evaluator::production_id_entry(size_t p) const {
	trefs body;
	for (const auto& c : g()[p]) {
		trefs conj;
		for (const auto& l : c)
			conj.push_back(l.nt() && !g().is_icase_literal(l.n())
				? jt::build_number(
				static_cast<double>(l.n())) : jt::_null());
		body.push_back(jt::build_array(conj));
	}
	const std::string* guard = g().production_guard(p);
	return jt::build_object({
		jt::build_pair(tp::index,
			jt::build_number(static_cast<double>(p))),
		jt::build_pair(tp::head, jt::build_number(
			static_cast<double>(g()(p).n()))),
		jt::build_pair(tp::body, jt::build_array(body)),
		jt::build_pair(tp::guard,
			guard ? jt::build_string(*guard) : jt::_null()),
		jt::build_pair(tp::conjunctive,
			jt::build_bool(g().conjunctive(p))),
		jt::build_pair(tp::prefix_test,
			jt::build_bool(g().has_negation_prefix(p))),
		jt::build_pair(tp::suffix_test,
			jt::build_bool(g().has_suffix_test(p))) });
}

tref tgf_repl_evaluator::productions_value(const char* key,
	const std::string& symbol, const std::set<size_t>& ps) const
{
	trefs prods, pids;
	for (size_t p : ps) {
		// a literal with /i shows in its source form, so its rule hides
		if (g().is_icase_literal(g()(p).n())) continue;
		prods.push_back(jt::build_string(production_string(p)));
		pids.push_back(production_id_entry(p));
	}
	return jt::build_object({
		jt::build_pair(key, jt::build_string(symbol)),
		jt::build_pair(tp::productions, jt::build_array(prods)),
		jt::build_pair(tp::production_ids, jt::build_array(pids)) });
}

bool tgf_repl_evaluator::reload(const string& new_tgf_file) {
	bintree<format::json::node>::gc_pause pause;
	const tref v = reload_data(new_tgf_file);
	const tref loaded = jt::get(v).find(tp::loaded);
	if (!loaded) return false;
	const std::string& name = *format::json::string_member(v, tp::grammar);
	if (!jt::get(loaded).get_bool()) {
		report.error(diagnostics::code::io_error,
			parser_strings::messages::reload_failed,
			{{parser_strings::label::path, name}});
		return false;
	}
	report.info(parser_strings::messages::reload_succeeded,
		{{parser_strings::label::path, name}});
	return true;
}

bool tgf_repl_evaluator::loads_allowed() {
	if (!fixed_grammar) return true;
	report.warning(parser_strings::messages::loading_grammars_unavailable);
	return false;
}

tref tgf_repl_evaluator::load_answer(bool loaded,
	const std::string& name) const
{
	return jt::build_object({
		jt::build_pair(tp::grammar, jt::build_string(name)),
		jt::build_pair(tp::loaded, jt::build_bool(loaded)) });
}

tref tgf_repl_evaluator::load_file_data(const std::string& filename) {
	return load_answer(load_file(filename), filename);
}

tref tgf_repl_evaluator::load_source_data(const std::string& name,
	const std::string& text, source_map sources)
{
	if (!loads_allowed()) return load_answer(false, name);
	return load_answer(load_source(name, text, std::move(sources)), name);
}

tref tgf_repl_evaluator::reload_data(const std::string& filename) {
	if (!loads_allowed()) return jt::build_object({});
	// A grammar loaded from text has no file to read, so it reloads the
	// stored text and ignores @p filename.
	if (grammar_from_source) {
		const std::string name = tgf_filename;
		return load_answer(load_source(name, grammar_source,
			used_sources), name);
	}
	if (!paths_allowed()) return jt::build_object({});
	return load_file_data(filename);
}

tref tgf_repl_evaluator::get_cmd(std::string_view name) {
	namespace ps = parser_strings;
	if (name.empty()) return jt::build_object({
		jt::build_pair(tp::options, option_values()) });
	if (!session_option(name)) {
		report.error(diagnostics::code::not_found,
			ps::messages::option_not_found,
			{ { ps::label::name, name } });
		return jt::build_object({});
	}
	return jt::build_object({
		jt::build_pair(tp::option, jt::build_string(name)),
		jt::build_pair(tp::value,
			build_option(idni::options().value(name))) });
}

tref tgf_repl_evaluator::option_values() const {
	const auto& opts = idni::options();
	trefs v;
	for (const auto& name : opts.names())
		if (session_option(name)) v.push_back(
			jt::build_pair(name, build_option(opts.value(name))));
	return jt::build_object(v);
}

bool tgf_repl_evaluator::session_option(std::string_view name) const {
	auto spec = idni::options().find(name);
	return spec && std::ranges::find(tgf_session_owners, spec->owner)
		!= tgf_session_owners.end();
}

tref tgf_repl_evaluator::set_cmd(std::string_view name,
	std::string_view text)
{
	if (!option_of_kind(name, std::nullopt)) return jt::build_object({});
	auto res = idni::options().set_text(name, text);
	const bool ok = !res.has_error();
	report.append(res.report());
	if (!ok) return jt::build_object({});
	return get_cmd(name);
}

tref tgf_repl_evaluator::set_option(std::string_view name,
	idni::option_value v)
{
	if (!option_of_kind(name, std::nullopt)) return jt::build_object({});
	auto res = idni::options().set(name, std::move(v));
	const bool ok = !res.has_error();
	report.append(res.report());
	if (!ok) return jt::build_object({});
	return get_cmd(name);
}

bool tgf_repl_evaluator::option_of_kind(std::string_view name,
	std::optional<option_kind> kind)
{
	namespace ps = parser_strings;
	if (!session_option(name)) {
		report.error(diagnostics::code::not_found,
			ps::messages::option_not_found,
			{ { ps::label::name, name } });
		return false;
	}
	if (!kind || kind_of(*idni::options().find(name)) == *kind)
		return true;
	report.error(diagnostics::code::type_error,
		ps::messages::option_value_kind,
		{ { ps::label::name, name } });
	return false;
}

tref tgf_repl_evaluator::list_cmd(std::string_view name,
	std::string_view text, bool add)
{
	if (!option_of_kind(name, option_kind::list))
		return jt::build_object({});
	auto entries = idni::detail::parse_value(option_kind::list, text,
		name);
	if (!entries.has_value()) {
		report.append(entries.report());
		return jt::build_object({});
	}
	return edit_option_list(name,
		std::get<option_list>(entries.value()), add);
}

tref tgf_repl_evaluator::edit_option_list(std::string_view name,
	const option_list& entries, bool add)
{
	if (!option_of_kind(name, option_kind::list))
		return jt::build_object({});
	auto list = idni::options().get<option_list>(name);
	for (const auto& e : entries) {
		auto it = std::find(list.begin(), list.end(), e);
		if (add && it == list.end()) list.push_back(e);
		else if (!add && it != list.end()) list.erase(it);
	}
	return set_option(name, std::move(list));
}

tref tgf_repl_evaluator::flag_cmd(std::string_view name,
	const function<bool(bool)>& update)
{
	if (!option_of_kind(name, option_kind::flag))
		return jt::build_object({});
	auto& opts = idni::options();
	// a value of the user, so `enable colors` forces colors like `set`
	report.append(opts.set(name,
		option_value{ update(opts.get<bool>(name)) }).report());
	return get_cmd(name);
}

// TODO (LOW) write proper help messages
static std::string help_text(const tgf_repl_evaluator& re, size_t nt,
	bool show_load_reload)
{
	using p = tgf_repl_parser;
	std::ostringstream os;
	// the session options of a kind, or all of them
	auto available = [&re](std::optional<option_kind> kind) {
		std::ostringstream os;
		os << "Available options:\n";
		const auto& opts = idni::options();
		for (const auto& name : opts.names()) {
			if (!re.session_option(name)) continue;
			auto spec = opts.find(name);
			if (kind && kind_of(*spec) != *kind) continue;
			std::string col = "  " + name;
			col.resize(std::max<size_t>(col.size() + 1, 25), ' ');
			os << col << spec->help << "\n";
		}
		return os.str();
	};
	const string all_available_options = available(std::nullopt);
	const string bool_available_options = available(option_kind::flag);
	const string list_available_options = available(option_kind::list);
	switch (nt) {
	case p::help_sym: os
		<< "tgf commands:\n"
		<< "  help or h                    print this help\n"
		<< "  help <command>               print help for a command\n"
		<< "  quit, q, exit or e           exit the repl\n"
		<< "  version or v                 print version\n"
		<< "  clear or cls                 clears the screen\n"
		<< "\n"
		<< "settings commands:\n"
		<< "  get                          get options' values\n"
		<< "  set                          set option's value\n"
		<< "  toggle                       toggle option's value\n"
		<< "  enable                       set option's value to on\n"
		<< "  disable                      set option's value to off\n"
		<< "  add                          add value to the list\n"
		<< "  delete                       remove value from the list\n"
		<< "\n"
		<< "grammar commands:\n"
		<< "  grammar or g                 show TGF grammar\n"
		<< "  internal-grammar, igrammar, ig or i\n"
		<< "                               show TGF grammar\n"
		<< "  start or s                   show or change start symbol\n"
		<< "  unreachable or u             show unreachable productions\n"
		<< "\n"
		<< (show_load_reload
			? "  load or l                   load a TGF file\n"
			  "  reload or r                 reload current TGF file\n"
			: "")
		<< "parsing commands:\n"
		<< "  parse or p                   parse input\n"
		<< "  parse file, parse_file, pf or f\n"
		<< "                               parse input file\n"
		<< "\n";
		break;
	case p::version_sym: os
		<< "version or v prints out current TGF commit id\n";
		break;
	case p::quit_sym: os
		<< "command: quit or exit\n"
		<< "short: q or e\n"
		<< "\texits the repl\n";
		break;
	case p::clear_sym: os
		<< "command: clear\n"
		<< "short: cls\n"
		<< "\tclears the screen\n";
		break;
	case p::get_sym: os
		<< "command: get [<option>]\n"
		<< "\tprints the value of the given option\n"
		<< "\tprints all option values if no option provided\n"
		<< "\n"
		<< all_available_options;
		break;
	case p::set_sym: os
		<< "command: set <option> [=] <value>\n"
		<< "\tsets value of the given option\n"
		<< "\n"
		<< all_available_options;
		break;
	case p::toggle_sym: os
		<< "command: toggle <option>\n"
		<< "short: tog\n"
		<< "\t toggles value between on/off of the given option\n"
		<< "\n"
		<< bool_available_options;
		break;
	case p::enable_sym: os
		<< "command: enable <option>\n"
		<< "short: en\n"
		<< "\tsets the value of the given option to on\n"
		<< "\n"
		<< bool_available_options;
		break;
	case p::disable_sym: os
		<< "command: disable <option>\n"
		<< "short: dis\n"
		<< "\tsets the value of the given option to off\n"
		<< "\n"
		<< bool_available_options;
		break;
	case p::add_sym: os
		<< "command: add <option> <value>\n"
		<< "\tadds the value to the given option list\n"
		<< "\n"
		<< list_available_options;
		break;
	case p::del_sym: os
		<< "command: delete <option> <value>\n"
		<< "or: del, remove, rem or rm\n"
		<< "\tremoves the value from the given option list\n"
		<< "\n"
		<< list_available_options;
		break;
	case p::load_sym: os
		<< "command: load \"TGF filepath\"\n"
		<< "short: l\n"
		<< "\tload a TGF file from drive\n";
		break;
	case p::start_sym: os
		<< "command: start [<start symbol>]\n"
		<< "short: s\n"
		<< "\tset a new start symbol for parsing"
		<< "\tprint the current start symbol if no argument\n";
		break;
	case p::grammar_sym: os
		<< "command: grammar\n"
		<< "short: g\n"
		<< "\tprints the actual TGF file\n";
		break;
	case p::igrammar_sym: os
		<< "command: internal-grammar [<start symbol>]\n"
		<< "or: igrammar\n"
		<< "short: ig or i\n"
		<< "\tprints the internal grammar\n"
		<< "\tif start symbol provided prints the internal sub-grammar\n";
		break;
	case p::unreachable_sym: os
		<< "command: unreachable [<symbol>]\n"
		<< "short: u\n"
		<< "\tprints unreachable production rules for provided symbol\n"
		<< "\tif no symbol provided prints unreachable rules for start symbol\n";
		break;
	case p::parse_sym: os
		<< "command: parse <input>\n"
		<< "short: p\n"
		<< "\tparse the given input\n";
		break;
	case p::parse_file_sym: os
		<< "command: parse file \"<input file>\"\n"
		<< "or: parse_file\n"
		<< "short: pf or f\n"
		<< "\tparse the given input file\n";
		break;
	}
	return os.str();
}

cmd_result tgf_repl_evaluator::run_command(size_t nt,
	const std::function<tref()>& body)
{
	cmd_result res;
	res.cmd = name_of(nt);
	tref data = nullptr;
	{
		auto _ = report.open_if(
			idni::options().get<bool>("measure")
				|| nt == tgf_repl_parser::parse_cmd,
			tgf_repl_parser_data::nts().get(nt),
			idni::diagnostics::code::info_micros);
		data = body();
	}
	if (data) res.data = jt::geth(data);
	res.report = std::move(report);
	report.clear();
	if (res.report.has_error()) res.status = cmd_status::error;
	return res;
}

tref tgf_repl_evaluator::parse_file_command(const std::string& filename) {
	if (!paths_allowed()) return nullptr;
	return parse(filename);
}

tref tgf_repl_evaluator::load_command(const std::string& filename) {
	if (!loads_allowed() || !paths_allowed()) return nullptr;
	return load_file_data(filename);
}

cmd_result tgf_repl_evaluator::run(size_t nt, std::string_view argument) {
	using p = tgf_repl_parser;
	return run_command(nt, [&]() -> tref {
		switch (nt) {
		case p::parse_cmd:
			return parse(argument.data(), argument.size());
		case p::parse_file_cmd:
			return parse_file_command(std::string(argument));
		case p::load_cmd:
			return load_command(std::string(argument));
		default:
			report.error(diagnostics::code::invalid_argument,
				parser_strings::messages::unknown_command);
			return nullptr;
		}
	});
}

cmd_result tgf_repl_evaluator::run(const trv& s) {
	using p = tgf_repl_parser;
	const auto nt = s | tt::nonterminal;
	cmd_result res = run_command(nt, [&]() -> tref {
		tref data = nullptr;
		switch (nt) {
		case p::quit_cmd:
			break;
		case p::clear_cmd:
			if (front) front->clear();
			break;
		case p::help_cmd: {
			auto optarg = s | p::help_arg
					| tt::only_child | tt::nonterminal;
			size_t target = optarg
				? static_cast<size_t>(optarg)
				: static_cast<size_t>(p::help_sym);
			data = jt::build_object({
				jt::build_pair(tp::command,
					jt::build_string(name_of(target))),
				jt::build_pair(tp::text, jt::build_string(
					help_text(*this, target,
						!fixed_grammar))) });
			break;
		}
		case p::version_cmd: {
			data = jt::build_object({ jt::build_pair(tp::version,
				jt::build_string(tauparser::full_version())) });
			break;
		}
		case p::license_cmd: {
			data = jt::build_object({ jt::build_pair(tp::license,
				jt::build_string(tauparser::license)) });
			break;
		}
		case p::get_cmd:
			data = get_cmd(option_name(s));
			break;
		case p::set_cmd:
			data = set_cmd(option_name(s),
				option_text(s));
			break;
		case p::toggle_cmd:
			data = flag_cmd(option_name(s),
				[](bool b) { return !b; });
			break;
		case p::enable_cmd:
			data = flag_cmd(option_name(s),
				[](bool) { return true; });
			break;
		case p::disable_cmd:
			data = flag_cmd(option_name(s),
				[](bool) { return false; });
			break;
		case p::add_cmd:
			data = list_cmd(option_name(s),
				option_text(s), true);
			break;
		case p::del_cmd:
			data = list_cmd(option_name(s),
				option_text(s), false);
			break;
		case p::reload_cmd:
			if (!require_grammar()) break;
			data = reload_data(tgf_filename);
			break;
		case p::load_cmd: {
			auto n = s | p::filename;
			auto filename = unquote(n | tt::terminals, report);
			if (report.has_error()) break;
			data = load_command(filename);
			break;
		}
		case p::start_cmd: {
			auto n = s | p::symbol;
			bool changed = false;
			if (n.has_value()) {
				auto written = idni::options().set_text("start",
					n | tt::terminals);
				changed = !written.has_error();
				report.append(written.report());
			}
			const string start = start_symbol();
			data = jt::build_object({
				jt::build_pair(tp::start, start.empty()
					? jt::_null() : jt::build_string(start)),
				jt::build_pair(tp::changed,
					jt::build_bool(changed)) });
			break;
		}
		case p::igrammar_cmd: {
			if (!require_grammar()) break;
			auto n = s | p::symbol;
			string start = n.has_value()
				? n | tt::terminals : start_symbol();
			data = productions_value(tp::start, start,
				g().reachable_productions(g().nt(start)));
			break;
		}
		case p::grammar_cmd: {
			if (!require_grammar()) break;
			data = jt::build_object({
				jt::build_pair(tp::file,
					jt::build_string(tgf_filename)),
				jt::build_pair(tp::source,
					jt::build_string(grammar_source)) });
			break;
		}
		case p::unreachable_cmd: {
			if (!require_grammar()) break;
			auto n = s | p::symbol;
			string start = n.has_value()
				? n | tt::terminals : start_symbol();
			data = productions_value(tp::symbol, start,
				g().unreachable_productions(g().nt(start)));
			break;
		}
		case p::parse_cmd: {
			string input{};
			auto i = s | p::parse_input;
			if (auto seq = i | p::parse_input_char_seq;
				seq.has_value()) input = seq | tt::terminals;
			else if (auto qstr = i | p::quoted_string;
				qstr.has_value()) input = unquote(
					qstr | tt::terminals, report);
			data = parse(input.c_str(), input.size());
			break;
		}
		case p::parse_file_cmd: {
			auto n = s | p::filename;
			auto filename = unquote(n | tt::terminals, report);
			if (report.has_error()) break;
			data = parse_file_command(filename);
			break;
		}
		default:
			report.error(diagnostics::code::invalid_argument,
				parser_strings::messages::unknown_command);
			break;
		}
		return data;
	});
	if (nt == p::quit_cmd && res.status != cmd_status::error)
		res.status = cmd_status::quit;
	return res;
}

eval_result tgf_repl_evaluator::run(const std::string& src) {
	return run_statements(src, [this](const trv& s) { return run(s); });
}

void tgf_repl_evaluator::on_parsed(tgf_repl_parser::result& res) {
	if (opt.json) return;
	res.print_ambiguous_nodes(cout);
	if (idni::options().get<bool>("debug")) {
		bintree<format::json::node>::gc_pause pause;
		cmd_result graph;
		graph.cmd = name_of(tgf_repl_parser::parse_cmd);
		graph.data = jt::geth(jt::build_object({
			jt::build_pair(tp::tree, format::ast_json::node_to_tree<
				tgf_repl_parser::tree>(res.get_shaped_tree2())) }));
		cout << "input command graph:\n";
		render_text(graph, cout);
	}
}

cmd_result tgf_repl_evaluator::run_statement(const trv& s) {
	print_tree_as_text(true);
	cmd_result r = run(s);
	print_tree_as_text(false);
	render_text(r, cout);
	return r;
}

void tgf_repl_evaluator::end_answer() {
	cout << endl;
}

tref tgf_repl_evaluator::state() const {
	return state_value(*this);
}

tgf_repl_evaluator::tgf_repl_evaluator(std::string tgf_file)
	: tgf_repl_evaluator(std::move(tgf_file), options{})
{
}

tgf_repl_evaluator::tgf_repl_evaluator(std::string tgf_file, options opt)
	: tgf_repl_evaluator_base(opt), tgf_filename(std::move(tgf_file))
{
	reset_parse_options();
	reset_load_options();
	load_file(tgf_filename);
	bind_repl_options();
}

tgf_repl_evaluator::tgf_repl_evaluator(options opt)
	: tgf_repl_evaluator_base(opt)
{
	reset_parse_options();
	reset_load_options();
	owned_nts = make_unique<nonterminals_type>();
	owned_g = make_unique<grammar_type>(*owned_nts);
	owned_p = make_unique<parser_type>(*owned_g,
		default_parser_options<char_type, terminal_type>());
	p_ = owned_p.get();
	bind_grammar_options();
	report.append(p().bind_options().report());
	bind_repl_options();
}

tgf_repl_evaluator::tgf_repl_evaluator(
	parser_type& parser,
	std::string display_name,
	std::string grammar_source)
	: tgf_repl_evaluator(parser, std::move(display_name),
		std::move(grammar_source), options{})
{
}

tgf_repl_evaluator::tgf_repl_evaluator(
	parser_type& parser,
	std::string display_name,
	std::string grammar_source,
	options opt)
	: tgf_repl_evaluator(parser, std::move(display_name),
		std::move(grammar_source), source_map{}, opt)
{
}

tgf_repl_evaluator::tgf_repl_evaluator(
	parser_type& parser,
	std::string display_name,
	std::string grammar_source,
	source_map sources,
	options opt)
	: tgf_repl_evaluator_base(opt),
	  fixed_grammar(true),
	  grammar_loaded(true),
	  tgf_filename(std::move(display_name)),
	  grammar_source(std::move(grammar_source)),
	  used_sources(std::move(sources)),
	  p_(&parser)
{
	reset_parse_options();
	reset_load_options();
	bind_grammar_options();
	report.append(p().bind_options().report());
	bind_repl_options();
}

// A fixed grammar usually outlives the evaluator, and the repository of
// the thread can end before it.
tgf_repl_evaluator::~tgf_repl_evaluator() {
	if (p_) {
		g().unbind_options();
		p().unbind_options();
	}
	if (repl_options_bound)
		for (const auto& o : tgf_repl_option_set().options)
			idni::options().unbind(o.name);
}

// Load warnings and errors belong in the JSON summary, not in each test row.
static int run_tests(tgf_repl_evaluator& re, const vector<string>& files,
	bool json)
{
	auto& p = re.p();
	bintree<format::json::node>::gc_pause pause;
	using char_t = tgf_repl_evaluator::char_type;
	using term_t = tgf_repl_evaluator::terminal_type;
	using test_t = tgf_test<char_t, term_t>;
	test_t t;
	int ret = 0;
	size_t total_passed = 0, total_failed = 0;
	for (const auto& file : files) {
		vector<test_t::case_result> cases;
		if (!json) cout << "running test: " << file << endl;
		auto r = t.run_from_file(p, file, json ? &cases : nullptr);
		if (r.ret) ret = r.ret;
		total_passed += r.passed;
		total_failed += r.failed;
		for (const auto& c : cases) {
			tref tc = jt::build_object({
				jt::build_pair("file", jt::build_string(file)),
				jt::build_pair("matcher",
					jt::build_string(c.matcher)),
				jt::build_pair("input", jt::build_string(c.input)),
				jt::build_pair("passed", jt::build_bool(c.passed)),
				jt::build_pair("message",
					jt::build_string(c.message)) });
			format::json::write_line(jt::build_object({
				jt::build_pair("test_case", tc) }), cout);
		}
	}
	if (json) {
		auto n = [](size_t x) {
			return jt::build_number(static_cast<double>(x)); };
		trefs s{ jt::build_pair("files", n(files.size())),
			jt::build_pair("passed", n(total_passed)),
			jt::build_pair("failed", n(total_failed)),
			jt::build_pair("ok", jt::build_bool(ret == 0)) };
		if (auto rep = re.take_report(); rep.has_error() || rep.has_warning())
			s.push_back(jt::build_pair("report",
				jt::build_report(rep, true)));
		format::json::write_line(jt::build_object({
			jt::build_pair("test_summary", jt::build_object(s)) }),
			cout);
		return ret;
	}
	if (files.size() > 1)
		cout << "total: " << total_passed << " passed, "
			<< total_failed << " failed" << endl;
	return ret;
}

// The structs of the generator and of the server, with their fields bound
// to the options of one run of the tool.
struct tgf_tool {
	parser_gen_options gen;
	/// The depfile and the source data file of gen, empty without one.
	string depfile;
	string source_data;
	/// The grammar file of the command line, empty without one.
	string grammar_file;
#ifdef TAU_PARSER_BUILD_SERVE
	serve_options serve;
#endif
	diagnostics::report report;

	tgf_tool();
	~tgf_tool();
	tgf_tool(const tgf_tool&) = delete;
	tgf_tool& operator=(const tgf_tool&) = delete;

private:
	vector<string_view> bound;
};

tgf_tool::tgf_tool() {
	// a run starts from the defaults, also after a run on the same thread
	for (const auto& owner : { "global", "generator", "serve" })
		idni::options().reset(owner);
	auto bind = [this](string_view name, auto& field) {
		report.append(idni::options().bind(name, field).report());
		bound.push_back(name);
	};
	bind("char-type", gen.char_type);
	bind("terminal-type", gen.terminal_type);
	bind("utf8", gen.utf8);
	bind("name", gen.name);
	bind("output-dir", gen.output_dir);
	bind("output", gen.output);
	bind("depfile", depfile);
	bind("source-data", source_data);
	bind("namespace", gen.ns);
	bind("header-only", gen.header_only);
	bind("treemr", gen.treemr);
	bind("builders", gen.builders);
	bind("ast", gen.ast);
	bind("printer", gen.printer);
	bind("decoder", gen.decoder);
	bind("encoder", gen.encoder);
#ifdef TAU_PARSER_BUILD_SERVE
	bind("port", serve.port);
	bind("allowed-origin", serve.allowed_origins);
	bind("max-sessions", serve.max_sessions);
	bind("idle-timeout", serve.idle_timeout_minutes);
	bind("session-memory", serve.session_memory_mb);
	bind("max-line", serve.max_line);
	bind("write-timeout", serve.write_timeout_seconds);
	bind("first-line-timeout", serve.first_line_timeout_seconds);
	bind("max-pending", serve.max_pending);
	bind("max-open-requests", serve.max_open_requests);
	bind("max-answer", serve.max_answer);
	bind("max-stderr-line", serve.max_stderr_line);
	bind("detached-buffer", serve.detached_buffer);
	bind("end-timeout", serve.end_timeout_seconds);
	bind("log-dir", serve.log_dir);
	bind("no-log", serve.no_log);
	bind("debug-sessions", serve.debug_sessions);
	bind("tls", serve.tls);
	bind("tls-cert", serve.tls_cert_file);
	bind("tls-key", serve.tls_key_file);
#endif
}

tgf_tool::~tgf_tool() {
	for (const auto& name : bound) idni::options().unbind(name);
}

// A compiler needs to accept only 65536 characters in one literal. A cut at
// a line end, or else before the lead byte of a UTF-8 sequence, keeps each
// part valid UTF-8.
static vector<string_view> literal_parts(string_view text) {
	constexpr size_t part_max = 60000;
	vector<string_view> parts;
	while (!text.empty()) {
		size_t cut = text.size();
		if (cut > part_max) {
			cut = text.substr(0, part_max).rfind('\n');
			if (cut != string_view::npos) ++cut;
			else for (cut = part_max; cut > 1
				&& (static_cast<unsigned char>(text[cut]) & 0xC0)
					== 0x80; --cut) {}
		}
		parts.push_back(text.substr(0, cut));
		text.remove_prefix(cut);
	}
	// an array needs one element
	if (parts.empty()) parts.emplace_back();
	return parts;
}

static string raw_literal(string_view part) {
	string delim = "TGF_GRAMMAR";
	for (size_t n = 1; part.find(")" + delim + "\"") != string_view::npos;
		++n) delim = "TGF_GRAMMAR_" + std::to_string(n);
	return "R\"" + delim + "(" + string(part) + ")" + delim + "\"";
}

// Each entry is one part of a text: an empty name for the main text, else
// the logical name of a used file.
static string source_data(const tgf_repl_evaluator& re) {
	ostringstream os;
	auto add = [&os](const string& name, string_view text) {
		for (auto part : literal_parts(text))
			os << "{ \"" << escapes::encode(name, escapes::c_like)
				<< "\", " << raw_literal(part) << " },\n";
	};
	add({}, re.source());
	for (const auto& [name, text] : re.grammar_sources()) add(name, text);
	return os.str();
}

// A path in Make syntax, which Ninja reads too. Make reads a run of
// backslashes as escapes only before a space or a '#'.
static string depfile_path(const fs::path& p) {
	string s = fs::to_utf8(fs::lexically_normal(p)), out;
#ifdef _WIN32
	ranges::replace(s, '\\', '/');
#endif
	size_t backslashes = 0;
	for (char c : s) {
		if (c == ' ' || c == '#') out.append(backslashes + 1, '\\');
		else if (c == '$') out += '$';
		backslashes = c == '\\' ? backslashes + 1 : 0;
		out += c;
	}
	return out;
}

// The rule of the first file of gen on the files that the load read. A
// load from text read no file, so its used files stand beside the main file.
static string depfile_text(const tgf_repl_evaluator& re,
	const string& target)
{
	auto absolute = [](const string& file) {
		return fs::canonical(fs::to_path(file)).value_or(
			fs::to_path(file));
	};
	const auto& ids = re.grammar_identities();
	auto file = [&ids](const string& name) -> optional<fs::path> {
		auto it = ids.find(name);
		if (it == ids.end()) return nullopt;
		return fs::to_path(it->second);
	};
	const fs::path main = file({}).value_or(absolute(re.filename()));
	string text = depfile_path(absolute(target)) + ": "
		+ depfile_path(main);
	for (const auto& name : re.grammar_sources() | views::keys)
		text += " " + depfile_path(file(name).value_or(
			fs::beside(main, fs::to_path(name))));
	return text + "\n";
}

// The source data and the depfile of gen, after the parser files.
static bool write_gen_extras(const tgf_tool& tool,
	const tgf_repl_evaluator& re, const vector<string>& files,
	diagnostics::report& rep)
{
	auto write = [&rep](const string& file, const string& text) {
		auto w = fs::write(fs::to_path(file), text);
		rep.append(w.report());
		return w.has_value();
	};
	if (!tool.source_data.empty()
		&& !write(tool.source_data, source_data(re))) return false;
	if (!tool.depfile.empty() && !files.empty()
		&& !write(tool.depfile, depfile_text(re, files.front())))
			return false;
	return true;
}

/// True when @p type names a standard type with which no parse compiles.
/// Only the C++ compiler knows an alias, so each other name is usable.
static bool is_unusable_gen_type(const string& type,
	const std::set<std::string_view>& usable)
{
	static const std::set<std::string_view> standard{
		"bool", "char", "char16_t", "char32_t", "char8_t", "const",
		"double", "float", "int", "long", "short", "signed", "unsigned",
		"void", "volatile", "wchar_t", "std::byte", "std::int8_t",
		"std::int16_t", "std::int32_t", "std::int64_t", "std::uint8_t",
		"std::uint16_t", "std::uint32_t", "std::uint64_t" };
	std::istringstream is(type);
	vector<string> words;
	for (string word; is >> word; ) words.push_back(word);
	if (words.size() == 1 && usable.contains(words.front())) return false;
	return std::ranges::all_of(words, [](const string& word) {
		return standard.contains(word); });
}

static int gen_command(tgf_tool& tool, tgf_repl_evaluator& re) {
	bintree<format::json::node>::gc_pause pause;
	const bool json = idni::options().get<bool>("json");
	auto fail = [&](const diagnostics::report& rep) {
		if (json) format::json::write_line(json_result_response(
			cmd_status::error,
			tgf_command_spec(tgf_command::gen).name,
			jt::build_object({}), state_value(re), rep), cout);
		else tgf_repl_evaluator_base::print_report(rep, false,
			tgf_report_colors());
		return 1;
	};
	if (!re.require_grammar()) return fail(re.take_report());
	// the warnings of the load stay in the evaluator until here
	diagnostics::report rep = re.take_report();
	diagnostics::result<vector<string>> gr;
	// gen loads the source again with the terminals of the generated
	// parser: a char32_t parser reads code points, so a range keeps them
	auto generate = [&]<typename T>() {
		nonterminals<char, T> nts;
		// the texts of the load, so gen reads no file
		auto lg = [&] {
			describe_rules_scope describe(tool.gen.builders
				|| tool.gen.ast || tool.gen.printer);
			return tgf<char, T>::from_string(nts, re.source(),
				re.grammar_sources());
		}();
		// a loaded file reports the same diagnostics the second time
		if (re.has_fixed_grammar() || !lg.has_value())
			rep.append(lg.report());
		if (!lg.has_value()) return false;
		// a load rule of the REPL or argv also acts on gen
		std::vector<std::pair<std::string, option_value>> load_values;
		for (const auto& o : grammar_option_set().options)
			if (o.owner == "load") load_values.emplace_back(o.name,
				idni::options().value(o.name));
		options_repository own;
		options_scope scope(own);
		grammar<char, T> g = std::move(lg).value();
		if (g.size() == 0)
			rep.warning(parser_strings::messages::empty_grammar);
		rep.append(g.bind_options().report());
		re.write_argv_values();
		for (auto& [name, v] : load_values)
			rep.append(own.set(name, std::move(v)).report());
		rep.append(re.take_report());
		if (!rep.has_error())
			gr = generate_parser_cpp(re.filename(), g, tool.gen);
		return true;
	};
	// --utf8 sets both types of the generated parser
	auto trim_type = [](string& s) {
		const auto a = s.find_first_not_of(' ');
		if (a == string::npos) { s.clear(); return; }
		s = s.substr(a, s.find_last_not_of(' ') - a + 1);
	};
	if (!tool.gen.utf8) trim_type(tool.gen.terminal_type),
		trim_type(tool.gen.char_type);
	const string tt = tool.gen.utf8 ? "char32_t" : tool.gen.terminal_type;
	const string ct = tool.gen.utf8 ? "char" : tool.gen.char_type;
	const bool wide = tt == "char32_t";
	bool usable = true;
	auto refuse = [&](std::string_view message, const string& type) {
		rep.error(diagnostics::code::invalid_argument, message,
			{ { parser_strings::label::value, type } });
		usable = false;
	};
	// the header writes its names and values as strings of char
	if (is_unusable_gen_type(ct, { "char" }))
		refuse(parser_strings::messages::gen_char_type_unusable, ct);
	if (is_unusable_gen_type(tt, { "char", "char32_t", "bool" }))
		refuse(parser_strings::messages::gen_terminal_type_unusable, tt);
	if (!usable) return fail(rep);
	// a bit grammar writes its bits as the bytes 0 and 1, so it loads as char
	if (!(wide ? generate.template operator()<char32_t>()
		: generate.template operator()<char>())) return fail(rep);
	rep.append(gr.report());
	const bool ok = gr.has_value()
		&& write_gen_extras(tool, re, gr.value(), rep);
	if (json) {
		trefs files;
		if (gr.has_value())
			for (const auto& f : gr.value())
				files.push_back(jt::build_string(f));
		tref data = jt::build_object({
			jt::build_pair("files", jt::build_array(files)) });
		cmd_status st = ok ? cmd_status::ok : cmd_status::error;
		format::json::write_line(json_result_response(st,
			tgf_command_spec(tgf_command::gen).name, data,
			state_value(re), rep), cout);
		return st == cmd_status::error ? 1 : 0;
	}
	tgf_repl_evaluator_base::print_report(rep, false,
		tgf_report_colors());
	return ok ? 0 : 1;
}

// Print the derived character class report of the loaded grammar, one line
// per rule, grouped by state.
static void print_char_class_report(tgf_repl_evaluator& re) {
	using state = cc_rule_info<
		tgf_repl_evaluator::terminal_type>::state;
	auto& g = re.g();
	auto& nts = g.get_nts();
	auto report = g.derive_char_classes_report();
	auto print_group = [&](const char* title, state st) {
		cout << title << ":\n";
		for (const auto& e : report) {
			if (e.st != st) continue;
			cout << "\t" << nts.get(e.nt);
			if (st == state::rejected) cout << " " << e.reason;
			else {
				cout << " guards=";
				bool first = true;
				for (const auto& gd : e.guards)
					cout << (first ? "" : ",") << gd,
						first = false;
			}
			cout << "\n";
		}
	};
	print_group("derived", state::derived);
	print_group("inner", state::inner);
	print_group("unused", state::unused);
	print_group("rejected", state::rejected);
}

static int show_command(tgf_repl_evaluator& re) {
	bintree<format::json::node>::gc_pause pause;
	auto& opts = idni::options();
	const bool json = opts.get<bool>("json");
	if (!re.require_grammar()) {
		if (json) {
			format::json::write_line(json_result_response(
				cmd_status::error,
				tgf_command_spec(tgf_command::grammar).name,
				jt::build_object({}),
				state_value(re), re.take_report()), cout);
			return 1;
		}
		re.flush_report();
		return 1;
	}
	const string start = re.start_symbol();
	if (json) {
		tref v = re.productions_value(tp::start, start,
			re.g().reachable_productions(re.g().nt(start)));
		if (opts.get<bool>("nullable")) {
			trefs nl;
			for (const auto& [head, p] :
					re.g().nullable_recursive_productions())
				nl.push_back(jt::build_object({
					jt::build_pair(tp::symbol, jt::build_string(
						head.to_std_string())),
					jt::build_pair(tp::id, jt::build_number(
						static_cast<double>(head.n()))),
					jt::build_pair(tp::index, jt::build_number(
						static_cast<double>(p))),
					jt::build_pair("production",
						jt::build_string(
						re.production_string(p))) }));
			v = jt::set_member(v, "nullable", jt::build_array(nl));
		}
		format::json::write_line(json_result_response(cmd_status::ok,
			tgf_command_spec(tgf_command::grammar).name, v,
			state_value(re), re.take_report()), cout);
		return 0;
	}
	if (opts.get<bool>("grammar")) re.g().print_internal_grammar_for(
		cout, start, {}, true);
	if (opts.get<bool>("nullable"))
		re.g().check_nullable_recursive_production(cout);
	if (opts.get<bool>("char-class-report")) print_char_class_report(re);
	re.flush_report();
	return 0;
}

// Print the regular nonterminals that Earley predicts, the reasons of the
// others and the proof of the longest end, or the expression of each named
// nonterminal.
static int regular_command(const parsed_args& args, tgf_repl_evaluator& re) {
	if (!re.require_grammar()) return re.flush_report(), 1;
	const auto& g = re.g();
	auto& ri = g.regular();
	auto name = [&](size_t n) { return to_std_string(g.get_nts().get(n)); };
	// a parse decides a rule on first use, so decide the others here
	for (const auto& [n, e] : ri.exprs) g.regular_longest(n);
	cout << "reachable " << ri.reachable.size() << ", regular "
		<< ri.exprs.size() << ", not regular " << ri.reasons.size()
		<< ", predicted " << ri.predicted.size() << "\n";
	if (args.inputs.empty()) {
		// size, DFA states, referencing nonterminals, name
		vector<tuple<size_t, size_t, size_t, string>> rows;
		for (const auto& [n, users] : ri.predicted) {
			const auto e = ri.exprs.at(n);
			rows.emplace_back(ri.store.count(e),
				ri.store.automaton(e).complete(), users.size(), name(n));
		}
		sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
			return get<0>(a) != get<0>(b) ? get<0>(a) > get<0>(b)
				: get<3>(a) < get<3>(b);
		});
		cout << "predicted (size, DFA states, references, name):\n";
		for (const auto& [sz, st, refs, n] : rows)
			cout << "\t" << sz << "\t" << st << "\t" << refs << "\t"
				<< n << "\n";
		vector<pair<string, string>> fails;
		for (const auto& [n, why] : ri.reasons)
			fails.emplace_back(name(n), why);
		sort(fails.begin(), fails.end());
		cout << "not regular (name: reason):\n";
		for (const auto& [n, why] : fails)
			cout << "\t" << n << ": " << why << "\n";
		vector<string> longest;
		for (size_t n : ri.longest) longest.push_back(name(n));
		sort(longest.begin(), longest.end());
		cout << "longest end (name):\n";
		for (const auto& n : longest) cout << "\t" << n << "\n";
		vector<pair<string, string>> all;
		for (const auto& [n, why] : ri.all_ends)
			all.emplace_back(name(n), why);
		sort(all.begin(), all.end());
		cout << "all ends (name: reason):\n";
		for (const auto& [n, why] : all)
			cout << "\t" << n << ": " << why << "\n";
	}
	for (const auto& s : args.inputs) {
		auto it = find_if(ri.reachable.begin(), ri.reachable.end(),
			[&](size_t n) { return name(n) == s; });
		if (it == ri.reachable.end()) {
			cout << s << ": not reachable\n";
			continue;
		}
		if (auto r = ri.reasons.find(*it); r != ri.reasons.end()) {
			cout << s << ": not regular: " << r->second << "\n";
			continue;
		}
		const auto e = ri.exprs.at(*it);
		cout << s << " (size " << ri.store.count(e) << ", DFA states "
			<< ri.store.automaton(e).complete() << ") =\n\t"
			<< ri.store.show(e) << "\n";
		if (auto a = ri.all_ends.find(*it); a != ri.all_ends.end())
			cout << "\tall ends: " << a->second << "\n";
		else if (ri.longest.contains(*it)) cout << "\tlongest end\n";
	}
	re.flush_report();
	return 0;
}

static int serve_command(tgf_tool& tool, tgf_repl_evaluator& re) {
#ifndef TAU_PARSER_BUILD_SERVE
	(void)tool;
	(void)re;
	return command_line_error("tgf serve was not built: configure with "
		"-DTAU_PARSER_BUILD_SERVE=ON");
#else
	serve_options& opt = tool.serve;
	if (idni::options().given("ws-port"))
		opt.ws_port = idni::options().get<size_t>("ws-port");
	if (opt.ws_port && *opt.ws_port > 65535)
		return command_line_error("--ws-port must be between 0 and 65535");
	if (opt.port > 65535)
		return command_line_error("--port must be between 0 and 65535");
	if (opt.max_sessions < 1)
		return command_line_error("--max-sessions must be at least 1");
	if (opt.max_line < 1)
		return command_line_error("--max-line must be at least 1");
	if (opt.max_pending < 1)
		return command_line_error("--max-pending must be at least 1");
	if (opt.max_open_requests < 1)
		return command_line_error(
			"--max-open-requests must be at least 1");
	if (opt.max_answer < 1)
		return command_line_error("--max-answer must be at least 1");
	if (opt.tls && opt.tls_cert_file.empty())
		return command_line_error("--tls needs --tls-cert");
	if (opt.tls && opt.tls_key_file.empty())
		return command_line_error("--tls needs --tls-key");
	if (!opt.tls && (!opt.tls_cert_file.empty()
			|| !opt.tls_key_file.empty()))
		return command_line_error("--tls-cert and --tls-key need --tls");
	opt.evaluator = &re;
	opt.json = idni::options().get<bool>("json");
	auto r = tgf_serve_run(opt);
	// The line server marks a busy port with a port attribute and names no option.
	if (r.report().error_attr(parser_strings::label::port))
		r.report().info(opt.ws_port
			? "Use -p <port> for another TCP port or --ws-port <port> "
				"for another WebSocket port. Use 0 for a free port"
			: "Use -p <port> for another port, or -p 0 for a free port");
	// A warning (for example the Windows session memory note) is not an
	// error, so print the report even on a clean stop.
	tgf_repl_evaluator_base::print_report(r.report(), opt.json,
		tgf_report_colors());
	return r.has_value() ? r.value() : 1;
#endif
}

static int connect_command(const parsed_args& args, const tgf_tool& tool)
{
#ifndef TAU_PARSER_BUILD_SERVE
	(void)args;
	(void)tool;
	return command_line_error("tgf connect was not built: configure with "
		"-DTAU_PARSER_BUILD_SERVE=ON");
#else
	if (args.inputs.size() > 1) {
		command_line_error(tgf_one_address);
		idni::options().help(cerr,
			tgf_command_spec(tgf_command::connect).name);
		return 1;
	}
	return tgf_connect_command(args, tool.grammar_file);
#endif
}

// An editor shows a file while it changes, so an input that does not parse
// still gives the tokens of its parsed part and the fallback tokens, and 0.
static int highlight_command(tgf_repl_evaluator& re) {
	auto& opts = idni::options();
	const string infile = opts.get<string>("input");
	const string inexp  = opts.get<string>("input-expression");
	if (infile.size() && inexp.size())
		return command_line_error("multiple inputs specified, use either "
			"--input or --input-expression, not both");
	if (!re.require_grammar()) return re.flush_report(), 1;
	string text = inexp;
	if (infile == "-") text.assign(istreambuf_iterator<char>(cin),
		istreambuf_iterator<char>());
	else if (infile.size()) {
		auto read = fs::read(fs::to_path(infile));
		if (!read.has_value()) {
			tgf_repl_evaluator_base::print_report(read.report(), false,
				tgf_report_colors());
			return 1;
		}
		text = std::move(read.value());
	}
	basic_syntax_highlighting<tgf_repl_evaluator::terminal_type> hl(re.p());
	if (!hl.diagnostics().empty()) cerr << hl.diagnostics();
	auto tokens = hl.byte_tokens(text);
	tgf_repl_evaluator_base::print_report(re.take_report(), false,
		tgf_report_colors());
	// a warning about the text goes to stderr, and the tokens still go out
	tgf_repl_evaluator_base::print_report(tokens.report(), false,
		tgf_report_colors());
	if (!tokens.has_value()) return 1;
	if (opts.get<bool>("colors")) {
		cout << colored_text(text, tokens.value(), term::colors(true));
		return 0;
	}
	bintree<format::json::node>::gc_pause pause;
	const auto& names = token_legend::token_type_names();
	for (const auto& t : tokens.value())
		format::json::write_line(jt::build_object({
			jt::build_pair("start",
				jt::build_integer(static_cast<int64_t>(t.start))),
			jt::build_pair("end",
				jt::build_integer(static_cast<int64_t>(t.end))),
			jt::build_pair("line",
				jt::build_integer(static_cast<int64_t>(t.line))),
			jt::build_pair("col",
				jt::build_integer(static_cast<int64_t>(t.col))),
			jt::build_pair("type", jt::build_string(names[t.type])) }),
			cout);
	return 0;
}

// @p args holds the inputs without the grammar file.
static int run_command(const parsed_args& args, tgf_tool& tool,
	tgf_repl_evaluator& re)
{
	auto& opts = idni::options();
	auto is = [&args](tgf_command c) {
		return args.command == tgf_command_spec(c).name;
	};
	// A session child runs the JSON API for `tgf serve`, so it sets
	// no_server_paths itself and refuses a path a client sends. The
	// --session of connect names the session to attach to instead.
	if (string sid = opts.get<string>("session");
			!sid.empty() && is(tgf_command::repl))
		re.begin_server_session(sid);

	// the parser gives no answer for any input of such a grammar
	if ((is(tgf_command::grammar) || is(tgf_command::parse)
			|| is(tgf_command::highlight) || is(tgf_command::test)
			|| is(tgf_command::gen))
		&& re.has_negation_cycle_error())
	{
		if (opts.get<bool>("json"))
			format::json::write_line(json_result_response(
				cmd_status::error, args.command,
				jt::build_object({}), state_value(re),
				re.take_report()), cout);
		else re.flush_report();
		return 1;
	}
	if (is(tgf_command::grammar)) return show_command(re);

	if (is(tgf_command::highlight)) return highlight_command(re);

	if (is(tgf_command::regular)) return regular_command(args, re);

	if (is(tgf_command::serve)) return serve_command(tool, re);

	if (is(tgf_command::connect)) return connect_command(args, tool);

	if (is(tgf_command::gen)) return gen_command(tool, re);

	if (is(tgf_command::test)) {
		if (args.inputs.empty()) return command_line_error(
			"test command needs at least one file as an argument");
		int ret = run_tests(re, args.inputs, opts.get<bool>("json"));
		re.flush_report();
		return ret;
	}

	if (is(tgf_command::repl)) {
		const bool json = opts.get<bool>("json");
		const string eval = opts.get<string>("evaluate");
		if (json) {
			if (eval.size()) {
				bintree<format::json::node>::gc_pause pause;
				auto er = re.run(eval);
				format::json::write_line(json_eval_response(
					jt::_null(), er, state_value(re)), cout);
				return er.status == cmd_status::error ? 1 : 0;
			}
			return tgf_json_loop(re, cin, cout, tgf_json_max_line,
				opts.get<bool>("init-stdin"));
		}
		auto with_report_flush = [&](auto run) {
			re.flush_report();
			int ret = run();
			re.flush_report();
			return ret;
		};
		if (eval.size())
			return with_report_flush([&] {
				auto ran = re.eval(eval);
				if (ran.report().has_error())
					re.print_report(ran.report());
				return ran.has_value() ? ran.value() : 1;
			});
		return with_report_flush([&] {
			auto run = run_repl(re, opts.get<bool>("legacy-repl"),
				re.history);
			re.print_report(run.report());
			return run.has_value() ? run.value() : 1;
		});
	}

	if (is(tgf_command::parse)) {
		bintree<format::json::node>::gc_pause pause;
		const bool json = opts.get<bool>("json");
		string infile = opts.get<string>("input");
		string inexp  = opts.get<string>("input-expression");
		if (infile.size() && inexp.size())
			return command_line_error("multiple inputs specified, "
				"use either --input or --input-expression, not "
				"both");
		// The internal grammar prints first, and before the parse adds
		// to the report.
		if (!json && opts.get<bool>("grammar")) re.eval("i");
		cmd_result parse_result;
		parse_result.cmd = tgf_repl_evaluator_base::name_of(
			tgf_repl_parser::parse_cmd);
		tref data = nullptr;
		re.print_tree_as_text(!json);
		if (infile == "-") data = re.parse(cin);
		else if (infile.size()) data = re.parse(infile);
		else data = re.parse(inexp.c_str(), inexp.size());
		re.print_tree_as_text(false);
		parse_result.data = jt::geth(data);
		if (json) {
			if (opts.get<bool>("grammar")) {
				string start = re.start_symbol();
				auto prods = re.g().reachable_productions(
					re.g().nt(start));
				data = jt::set_member(data, tp::internal_grammar,
					re.productions_value(tp::start, start, prods));
			}
			if (opts.get<bool>("measure"))
				data = jt::set_member(data, "bintree_totals",
					bintree_process_totals_value());
			auto rep = re.take_report();
			cmd_status st = tgf_repl_evaluator_base::report_status(rep);
			format::json::write_line(json_result_response(st,
				parse_result.cmd, data, state_value(re), rep),
				cout);
			return st == cmd_status::error ? 1 : 0;
		}
		re.render_text(parse_result, cout);
		// A failed parse leaves its error in the report, as in --json.
		auto rep = re.take_report();
		tgf_repl_evaluator_base::print_report(rep, false,
			tgf_report_colors());
		if (opts.get<bool>("measure")) print_bintree_process_totals();
		return rep.has_error() || !re.has_grammar() ? 1 : 0;
	}
	return 0;
}

// Declare the options of the tool, the grammar, the parser and the
// evaluator, and put each option on its commands.
static diagnostics::result<void> declare_tgf_options(
	options_repository& repo)
{
	diagnostics::result<void> r;
	for (const auto* set : { &tgf_option_set(), &grammar_option_set(),
		&parser_option_set(), &tgf_repl_option_set() })
			if (!r.merge_ok(repo.declare(*set))) return r;
	for (const auto& [name, surface] : tgf_surfaces())
		r.merge(repo.add_surface(name, surface));
	return r;
}

// Write the environment and the command line through the options, then
// run the command. The grammar is loaded already, so the command line
// writes after its directives. With @p grammar_input the first input is
// the grammar file.
static int run_tool(int argc, char** argv, const args_config& cfg,
	tgf_tool& tool, tgf_repl_evaluator& re, bool grammar_input)
{
	if (!re.good()) return re.flush_report(), 1;
	int code = 0;
	auto read = tgf_read_args(argc, argv, cfg, code);
	if (!read) return code;
	parsed_args args = std::move(*read);

	re.set_argv_values(args.values);
	// A load option of argv applies only to a load after argv. The new
	// load makes the whole report again and reports its cycles itself.
	if (grammar_input && idni::options().get<bool>("unproductive-error")) {
		(void) re.take_report();
		if (!re.load_file(tool.grammar_file))
			return re.flush_report(), 1;
	}
	// argv sets the variant, and the variant decides the cycles
	else re.report_negation_cycles();
	if (grammar_input && !args.inputs.empty())
		args.inputs.erase(args.inputs.begin());
	// A server keeps the bytes it loaded, so a session and a reload see
	// the bytes of the load, not a later file change.
	if (args.command == tgf_command_spec(tgf_command::serve).name)
		re.make_grammar_source_backed();
	return run_command(args, tool, re);
}

int tgf_specialized_run(int argc, char** argv,
	tgf_repl_evaluator::parser_type& parser,
	const char* display_name,
	const char* grammar_source_c,
	tgf_repl_evaluator::source_map used_sources)
{
	const string grammar_source = grammar_source_c ? grammar_source_c : "";
	const string tgf_label = display_name ? display_name : "<compiled>";
	if (auto r = declare_tgf_options(idni::options()); r.has_error())
		return tgf_repl_evaluator_base::print_report(r.report(), false,
			tgf_report_colors()), 1;
	tgf_tool tool;
	if (!tool.report.empty())
		tgf_repl_evaluator_base::print_report(tool.report, false,
			tgf_report_colors());
	if (tool.report.has_error()) return 1;

	args_config cfg = tgf_args_config();
	cfg.name = tgf_label;
	cfg.help_header = tgf_label;
	cfg.description = "Tau Grammar Format (TGF) specialized grammar tool";

	tgf_repl_evaluator re(parser, tgf_label, grammar_source,
		std::move(used_sources), tgf_repl_evaluator::options{});
	return run_tool(argc, argv, cfg, tool, re, false);
}

int tgf_run(int argc, char** argv) {
	if (auto r = declare_tgf_options(idni::options()); r.has_error())
		return tgf_repl_evaluator_base::print_report(r.report(), false,
			tgf_report_colors()), 1;
	tgf_tool tool;
	if (!tool.report.empty())
		tgf_repl_evaluator_base::print_report(tool.report, false,
			tgf_report_colors());
	if (tool.report.has_error()) return 1;

	// The first argument names the grammar file unless it is a command
	// or an option.
	string tgf_file;
	if (argc > 1 && argv[1][0] != '-' && ranges::none_of(
		tgf_option_set().commands, [&](const command_spec& c) {
			return c.name == argv[1]; }))
				tgf_file = argv[1];
	if (tgf_file.empty()) {
		tgf_repl_evaluator re(tgf_repl_evaluator::options{});
		return run_tool(argc, argv, tgf_args_config(), tool, re, false);
	}
	if (!ifstream(tgf_file).good())
		return command_line_error(tgf_missing_grammar_file);
	tgf_repl_evaluator re(tgf_file);
	tool.grammar_file = tgf_file;
	return run_tool(argc, argv, tgf_args_config(), tool, re, true);
}

int tgf_main(int argc, char** argv) {
#ifdef _WIN32
	return win_utf8_main(argc, argv, tgf_run);
#else
	return tgf_run(argc, argv);
#endif
}

#ifdef TAU_PARSER_HAS_FTXUI
template struct repl_ftxui<tgf_repl_evaluator>;
#endif

} // namespace idni
