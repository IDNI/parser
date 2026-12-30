// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <climits>
#include <cstdio>

#include "parser.h"
#include "utility/text_position.h"

#if defined(TAU_PARSER_MEASURE_SCOPES) \
	|| defined(TAU_PARSER_MEASURE_COUNTERS)
#include "utility/measure.h"
#endif

namespace idni {

/// The node of a pack member that is a forest node handle.
struct pack_handle_node {
	template <typename Handle>
	const auto& operator()(const Handle& h) const { return *h.operator->(); }
};

/// The node of a pack member that is a node value.
struct pack_value_node {
	template <typename Node>
	const Node& operator()(const Node& n) const { return n; }
};

// A contract that tests/doctest_tiebreak.cpp pins: the pack whose first
// child spans least wins, so a right-recursive list splits at each end.
// @p get gives the node of a pack member: a forest handle by default.
template <typename PackSet, typename Get = pack_handle_node>
typename PackSet::value_type pick_best_pack(const PackSet& packs,
	Get get = {})
{
	using pnode = std::remove_cvref_t<decltype(get(packs.begin()->front()))>;
	if (packs.size() <= 1)
		return packs.empty() ? typename PackSet::value_type{}
			: *packs.begin();
	// iterator views of the set: the pack index is a container
	// subscript for [k] and a signed difference for std::next, so
	// only an iterator keeps both free of a sign conversion
	std::vector<typename PackSet::const_iterator> cand;
	for (auto it = packs.begin(); it != packs.end(); ++it)
		cand.push_back(it);
	size_t maxk = cand.front()->size();
	for (auto it : cand)
		if (it->size() < maxk) maxk = it->size();
	size_t k = 0;
	while (k < maxk && cand.size() > 1) {
		size_t gspan = SIZE_MAX;
		std::vector<typename PackSet::const_iterator> gi;
		for (auto it : cand) {
			const auto& s = get((*it)[k]).second;
			size_t span = s[1] - s[0];
			if (span < gspan) {
				gspan = span; gi.clear();
				gi.push_back(it);
			} else if (span == gspan)
				gi.push_back(it);
		}
		cand = std::move(gi);
		k++;
	}
	// the set orders by hash, so a tie takes the least pack by content
	return **std::ranges::min_element(cand, [&get](auto a, auto b) {
		return pnode::pack_content_less(*a, *b, get);
	});
}

namespace detail {
template <typename Cont>
concept rehashable = requires(Cont& c) { c.rehash(0); };
// A dense table empties in place, because its move allocates in noexcept.
template <typename Cont>
void drop_container(Cont& c) {
	if constexpr (rehashable<Cont>) c.clear(), c.rehash(0);
	else { Cont e; std::swap(c, e); }
}
// A dense table allocates in its noexcept move, so a vector that holds one
// grows by a copy, which can throw, and never moves an element.
template <typename V>
void grow_by_copy(V& v, size_t n) {
	if (n <= v.size()) return;
	if (n > v.capacity()) {
		V grown;
		grown.reserve(std::max(n, 2 * v.capacity()));
		for (const auto& x : v) grown.push_back(x);
		v.swap(grown);
	}
	v.resize(n);
}
inline size_t peek_error_utf8(std::string_view s, size_t at, char32_t& cp) {
	if (at >= s.size()) return 0;
	return peek_codepoint(
		reinterpret_cast<const utf8char*>(s.data()) + at,
		s.size() - at, cp);
}
// A stray byte and a cut sequence count as one byte, shown as \xNN.
inline size_t error_char_size(std::string_view s) {
	char32_t cp = 0;
	const size_t n = peek_error_utf8(s, 0, cp);
	return n > 1 && n != SIZE_MAX ? n : 1;
}

// The escapes of a byte literal keep the text of an unexpected ASCII token.
inline void append_error_bytes(std::string& out, std::string_view s,
	bool escape_ascii)
{
	for (size_t i = 0; i < s.size(); ) {
		const unsigned char c = static_cast<unsigned char>(s[i]);
		// a run of ASCII bytes but NUL stays as it is
		auto plain = [](char b) {
			return static_cast<unsigned>(static_cast<unsigned char>(b))
				- 1u < 0x7fu;
		};
		if (!escape_ascii && plain(s[i])) {
			size_t j = i + 1;
			while (j < s.size() && plain(s[j])) ++j;
			out.append(s.data() + i, j - i), i = j;
			continue;
		}
		char32_t cp = 0;
		const size_t n = peek_error_utf8(s, i, cp);
		if (escape_ascii && n == 1) out += escapes::encode(
			s.substr(i, 1), escapes::tgf_char);
		else if (c == 0) out += "\\0";
		else if (n != SIZE_MAX && n != 0) out.append(s.data() + i, n);
		else {
			char hex[5];
			std::snprintf(hex, sizeof hex, "\\x%02x", c);
			out += hex, i += 1;
			continue;
		}
		i += n;
	}
}

} // namespace detail

template <typename C, typename T>
std::ostream& operator<<(std::ostream& os,
	const std::pair<lit<C, T>, std::array<size_t, 2>>& obj)
{
	return os << obj.first << "[" << obj.second[0] << ","
					<< obj.second[1] << "]";
}

//------------------------------------------------------------------------------

template <typename C, typename T>
parser<C, T>::item::item(size_t set, size_t prod, size_t con, size_t from,
	size_t dot) :
	set(static_cast<uint32_t>(set)),
	prod(static_cast<uint32_t>(prod)),
	from(static_cast<uint32_t>(from)),
	con(static_cast<uint16_t>(con)),
	dot(static_cast<uint16_t>(dot))
{
	DBG(assert(set <= UINT32_MAX);)
	DBG(assert(prod <= UINT32_MAX);)
	DBG(assert(from <= UINT32_MAX);)
	DBG(assert(con <= UINT16_MAX);)
	DBG(assert(dot <= UINT16_MAX);)
}
template <typename C, typename T>
bool parser<C, T>::item::operator<(const item& i) const {
	if (set  != i.set)  return set  < i.set;
	if (prod != i.prod) return prod < i.prod;
	if (con  != i.con)  return con  < i.con;
	if (from != i.from) return from < i.from;
	return dot < i.dot;
}
template <typename C, typename T>
bool parser<C, T>::item::operator==(const item& i) const {
	return set == i.set && prod == i.prod && con == i.con &&
		from == i.from && dot == i.dot;
}
//------------------------------------------------------------------------------
template <typename C, typename T>
parser<C, T>::input::input(const C* data, size_t l, size_t max_l,
	decoder_type decoder, int_type eof) :
		itype(POINTER), e(eof), decoder(decoder), mm(),
		l(l), max_l(max_l > l ? l : max_l), d(data) {}
// the decoder is set, so each read takes the terminals, and it never runs
template <typename C, typename T>
parser<C, T>::input::input(std::vector<T> terminals) : itype(POINTER),
	decoder([](input&) { return std::vector<T>{}; }), mm(), l(0),
	max_l(0), d(0), ts(std::move(terminals)) {}
template <typename C, typename T>
parser<C, T>::input::input(std::basic_istream<C>& is, size_t max_l,
	decoder_type decoder, int_type eof) : itype(STREAM), e(eof),
	decoder(decoder), mm(), l(0), max_l(max_l), d(0), sb(is.rdbuf()),
	sgood(sb != nullptr)
{
	// A byte stream keeps its terminals so lookahead cannot move its cursor.
	if constexpr (std::is_same_v<C, T>) if (!this->decoder)
		this->decoder = [](input& in) -> std::vector<T> {
			if (in.eof()) return {};
			const T ch = in.cur();
			in.next();
			return { ch };
		};
}
template <typename C, typename T>
parser<C, T>::input::input(const std::string& filename, size_t max_l,
	decoder_type decoder, int_type eof,
	idni::diagnostics::report* diag) : itype(MMAP), e(eof),
	decoder(decoder),
#ifdef _WIN32
	mm(fs::to_path(filename), 0, fs::MMAP_READ),
#else
	mm(filename, 0, fs::MMAP_READ),
#endif
	l(mm.size()),
	max_l(max_l), d(reinterpret_cast<const C*>(mm.data()))
{
	if (mm.has_error() && diag) diag->append(mm.report());
}
#ifdef _WIN32
template <typename C, typename T>
parser<C, T>::input::input(const std::wstring& filename, size_t max_l,
	decoder_type decoder, int_type eof,
	idni::diagnostics::report* diag) : itype(MMAP), e(eof),
	decoder(decoder), mm(filename, 0, fs::MMAP_READ), l(mm.size()),
	max_l(max_l), d(reinterpret_cast<const C*>(mm.data()))
{
	if (mm.has_error() && diag) diag->append(mm.report());
}
#else
template <typename C, typename T>
parser<C, T>::input::input(int fd, size_t max_l, decoder_type decoder,
	int_type eof) : itype(MMAP), e(eof), decoder(decoder),
	l(0), max_l(max_l), d(0)
{
	if (fd != -1) {
		const off_t fsize = lseek(fd, 0, SEEK_END);
		if (fsize == -1) d = 0, l = 0, max_l = 0;
		else {
			l = static_cast<size_t>(fsize);
			if (l == 0 || (max_l > 0 && l > max_l)) l = max_l;
			void* r = mmap(nullptr, l, PROT_READ, MAP_PRIVATE, fd, 0);
			if (r == MAP_FAILED) d = 0, l = 0, max_l = 0;
			else d = reinterpret_cast<const C*>(r);
		}
		close(fd);
	}
}
#endif

template <typename C, typename T>
parser<C, T>::input::~input() {
	//if (itype == MMAP && d != 0) munmap(const_cast<C*>(d), l);
}
template <typename C, typename T>
bool parser<C, T>::input::good() const {
	return    itype == STREAM ? sgood
		: itype == MMAP   ? !mm.has_error()
		:                   true;
}

template <typename C, typename T>
bool parser<C, T>::input::isstream() const { return itype == STREAM; }
template <typename C, typename T>
void parser<C, T>::input::clear() { if (isstream()) sgood = sb != nullptr; }
template <typename C, typename T>
C parser<C, T>::input::cur() {
	if (isstream()) return static_cast<C>(sgood && (!max_l || cn < max_l)
		? sb->sgetc() : e);
	return static_cast<C>(n < l && (max_l == 0 || n < max_l) ? d[n] : e);
}
template <typename C, typename T>
bool parser<C, T>::input::next() {
	if (isstream()) {
		if (!sgood || (max_l && cn >= max_l)) return false;
		const std::streamoff off = sb->pubseekoff(0, std::ios_base::cur,
							std::ios_base::in);
		n = off == -1 ? 0 : static_cast<size_t>(off);
		int_type c = sb->sbumpc();
		const bool end = traits_type::eq_int_type(c, traits_type::eof())
			|| traits_type::eq_int_type(c, e);
		if (end) sgood = false;
		else ++cn;
		return l = n + (end ? 0 : 1), true;
	}
	return n < l && (max_l == 0 || n < max_l) ? ++n, ++cn, true : false;
}
template <typename C, typename T>
size_t parser<C, T>::input::pos() { return n; }
template <typename C, typename T>
bool parser<C, T>::input::eof() {
	// The end is a position. A character whose value casts to e is input,
	// unless the caller set e to a character value.
	if (isstream()) {
		if (!sgood || (max_l && cn >= max_l)) return true;
		const int_type c = sb->sgetc();
		return traits_type::eq_int_type(c, traits_type::eof())
			|| traits_type::eq_int_type(c, e);
	}
	if (n >= l || (max_l != 0 && n >= max_l)) return true;
	return traits_type::eq_int_type(traits_type::to_int_type(d[n]), e);
}
template <typename C, typename T>
C parser<C, T>::input::at(size_t p) {
	if (isstream()) return traits_type::to_char_type(stream_at(p));
	if (p >= l || (max_l != 0 && p >= max_l)) return static_cast<C>(e);
	return d[p];
}
template <typename C, typename T>
typename parser<C, T>::int_type parser<C, T>::input::stream_at(size_t p) {
	// next() takes its position from the stream, so a read here keeps it
	const std::streampos back = sb->pubseekoff(0, std::ios_base::cur,
							std::ios_base::in);
	// a failed seek keeps the old position, whose byte is not the byte at p
	const bool at_p = sb->pubseekpos(static_cast<std::streamoff>(p),
		std::ios_base::in) != std::streampos(std::streamoff(-1));
	const int_type c = at_p ? sb->sgetc() : traits_type::eof();
	if (back != std::streampos(-1)) sb->pubseekpos(back, std::ios_base::in);
	return c;
}
template <typename C, typename T>
T parser<C, T>::input::tcur() {
	if (!decoder) if constexpr (std::is_same_v<C, T>) return cur();
	if (tp >= ts.size()) decode();
	if (ts.size() == 0 || tp >= ts.size()) return T();
	if (teof()) return /*std::cout << "{TEOF}",*/ T();
	return ts[tp];
}
template <typename C, typename T>
bool parser<C, T>::input::tnext() {
	if ((decoder && teof()) ||
		(!decoder && (eof() || !next()))) return false;
	return ++tp, true;
}
template <typename C, typename T>
void parser<C, T>::input::rewind() {
	DBG(assert(!isstream());)
	tp = 0;
	if (!decoder) n = cn = 0;
}
template <typename C, typename T>
size_t parser<C, T>::input::known_length() const {
	if (max_l) return max_l;
	if (isstream()) return 0;
	return l;
}
template <typename C, typename T>
size_t parser<C, T>::input::fixed_length() const {
	if (isstream()) return 0;
	return max_l && max_l < l ? max_l : l;
}
template <typename C, typename T>
size_t parser<C, T>::input::invalid_tpos() const { return bad_tp; }
template <typename C, typename T>
size_t parser<C, T>::input::invalid_pos() const { return bad_n; }
template <typename C, typename T>
size_t parser<C, T>::input::tpos() { return tp; }
template <typename C, typename T>
T parser<C, T>::input::tat(size_t p) {
	if (!decoder) return static_cast<T>(at(p));
	if (p >= ts.size()) return T();
	return ts[p];
}
template <typename C, typename T>
bool parser<C, T>::input::tavail(size_t p) {
	if (!decoder) {
		if (max_l && p >= max_l) return false;
		if (!isstream()) return p < l && !traits_type::eq_int_type(
			traits_type::to_int_type(d[p]), e);
		const int_type c = stream_at(p);
		return !traits_type::eq_int_type(c, traits_type::eof())
			&& !traits_type::eq_int_type(c, e);
	}
	while (p >= ts.size() && !eof()) decode();
	return p < ts.size();
}
template <typename C, typename T>
bool parser<C, T>::input::teof() {
	if (!decoder) return eof();
	if (tp >= ts.size()) decode();
	return tp >= ts.size();
}
template <typename C, typename T>
void parser<C, T>::input::decode() {
	if (!decoder || eof()) return;
	[[maybe_unused]] const size_t at = cn;
	std::vector<T> x = decoder(*this);
	// the decoder gives the end value of T for a sequence it cannot decode
	if constexpr (terminal_traits<T>::has_invalid_value) if (bad_tp == SIZE_MAX) {
		for (size_t i = 0; i != x.size(); ++i)
			if (is_invalid_terminal(x[i])) {
				bad_tp = ts.size() + i, bad_n = at;
				break;
			}
	}
	ts.insert(ts.end(), x.begin(), x.end());
}
//------------------------------------------------------------------------------
template <typename C, typename T>
parser<C, T>::parser(grammar<C, T>& g, options o) : g(g), o(o), po(o.parse_opts)
{
	prepare();
}

template <typename C, typename T>
parser<C, T>::parser(std::shared_ptr<grammar<C, T>> g_, options o)
	: owned_grammar_(std::move(g_)), g(*owned_grammar_), o(o),
	  po(o.parse_opts)
{
	prepare();
}

// The source unbinds before its fields move, so the repository keeps their
// values for the bind of this parser.
template <typename C, typename T>
parser<C, T>::parser(parser&& other)
	: parser(std::move(other), other.release_options())
{}

template <typename C, typename T>
parser<C, T>::parser(parser&& other, options_repository* repo)
	: debug(other.debug), debug_at(other.debug_at),
	  report_(std::move(other.report_)),
	  owned_grammar_(std::move(other.owned_grammar_)), g(other.g),
	  o(std::move(other.o)), po(std::move(other.po)),
	  in_(std::move(other.in_)),
	  indexes_corrupt_(other.indexes_corrupt_), S(std::move(other.S)),
	  packed_(std::move(other.packed_)), pack_chart_(other.pack_chart_),
	  snapshot_(std::move(other.snapshot_)),
	  revisit_(std::move(other.revisit_)),
	  reprocess_epoch_(other.reprocess_epoch_),
	  groups_(std::move(other.groups_)),
	  done_nts_(std::move(other.done_nts_)),
	  suffix_max_(std::move(other.suffix_max_)),
	  negation_hits_(std::move(other.negation_hits_)),
	  possible_nt_(std::move(other.possible_nt_)),
	  possible_list_(std::move(other.possible_list_)),
	  possible_conj_(std::move(other.possible_conj_)),
	  parked_next_(std::move(other.parked_next_)), pos_(other.pos_),
	  pos_ch_(other.pos_ch_), pos_at_end_(other.pos_at_end_),
	  pos_prev_(other.pos_prev_),
	  empty_memo_(std::move(other.empty_memo_)),
	  empty_memo_pos_(other.empty_memo_pos_),
	  cycle_(std::move(other.cycle_)),
	  fromS(std::move(other.fromS)), need_fromS(other.need_fromS),
	  cache(std::move(other.cache)), open_nt_(std::move(other.open_nt_)),
	  open_nts_(std::move(other.open_nts_)),
	  waiting_(std::move(other.waiting_)),
	  live_count(std::move(other.live_count)),
	  live_items(std::move(other.live_items)),
	  dead_rules(std::move(other.dead_rules)),
	  gcready(std::move(other.gcready)),
	  sorted_citem(std::move(other.sorted_citem)),
	  rsorted_citem(std::move(other.rsorted_citem)),
	  use_citem_index(other.use_citem_index),
	  any_conj(other.any_conj), any_neg(other.any_neg),
	  complete_memo(std::move(other.complete_memo)),
	  dyn_child_span(std::move(other.dyn_child_span)),
	  dyn_child_ids(std::move(other.dyn_child_ids)),
	  internal_dynamic_ctx(std::move(other.internal_dynamic_ctx)),
	  bin_tnt(std::move(other.bin_tnt)), tid(other.tid),
	  lr0_automata_(std::move(other.lr0_automata_))
{
	MC(cnt = std::move(other.cnt);)
	if (!repo) return;
	auto r = bind_to(*repo);
	DBG(assert(!r.has_error() && "a moved parser binds its options");)
}

template <typename C, typename T>
parser<C, T>::~parser() { unbind_options(); }

template <typename C, typename T>
idni::diagnostics::result<void> parser<C, T>::bind_options() {
	idni::diagnostics::result<void> r;
	if (options_repo_) return r;
	// qualified, because parser::options names the struct of the fields
	options_repository& repo = idni::options();
	if (!r.merge_ok(repo.declare(parser_option_set()))) return r;
	// a program of the parser sets the lock of its trees by name too
	r.merge(bind_tree_options(repo));
	r.merge(bind_to(repo));
	return r;
}

template <typename C, typename T>
idni::diagnostics::result<void> parser<C, T>::bind_to(
	options_repository& repo)
{
	idni::diagnostics::result<void> r;
	options_repo_ = &repo;
	// a parser can outlive the repository, so it must forget it then
	repo.add_detach(this, [this] { options_repo_ = nullptr; });
	auto& f = o.parse_opts;
	// parse() reads po, and po holds o.parse_opts between parses
	auto sync = [this] { po = o.parse_opts; };
	r.merge(repo.bind("first-sets", f.first_sets, sync));
	r.merge(repo.bind("regular-end-filter", f.regular_end_filter, sync));
	r.merge(repo.bind("regular-longest-end", f.regular_longest_end, sync));
	r.merge(repo.bind("lr0-states", f.lr0_states, sync));
	r.merge(repo.bind("lr0-check", f.lr0_check, sync));
	r.merge(repo.bind("regular-span-direct", f.regular_span_direct, sync));
	r.merge(repo.bind("regular-span-direct-check",
		f.regular_span_direct_check, sync));
	r.merge(repo.bind("recognize-only", f.recognize_only, sync));
	r.merge(repo.bind("find-error", f.find_error, sync));
	r.merge(repo.bind("stop-at-dead", f.stop_at_dead, sync));
	r.merge(repo.bind("build-shaping", build_grammar_shaping, [this] {
		o.parse_opts.build_shaping = build_grammar_shaping
			? &g.opt().shaping : nullptr;
		po = o.parse_opts;
	}));
	r.merge(repo.bind("gc", f.enable_gc, sync));
	r.merge(repo.bind("gc-lag", f.gc_lag, sync));
	r.merge(repo.bind("max-length", f.max_length, sync));
	// measure is the switch of every measurement
	r.merge(repo.bind("measure", f.measure, [this] {
		auto& m = o.parse_opts;
		if (m.measure) m.measure_scopes = m.measure_counters
			= m.measure_forest = m.measure_preprocess = true;
		po = o.parse_opts;
	}));
	r.merge(repo.bind("measure-each-pos", f.measure_each_pos, sync));
	r.merge(repo.bind("measure-forest", f.measure_forest, sync));
	r.merge(repo.bind("measure-preprocess", f.measure_preprocess, sync));
	r.merge(repo.bind("measure-scopes", f.measure_scopes, sync));
	r.merge(repo.bind("measure-counters", f.measure_counters, sync));
	r.merge(repo.bind("debug", f.debug, sync));
	r.merge(repo.bind("error-verbosity", f.error_verbosity,
		detail::error_verbosity_codec<C, T>{}, sync));
	r.merge(repo.bind("tree-path", f.tree_path, detail::tree_path_codec{},
		sync));
	return r;
}

template <typename C, typename T>
void parser<C, T>::unbind_options() {
	if (!options_repo_) return;
	for (const auto& opt : parser_option_set().options)
		options_repo_->unbind(opt.name);
	options_repo_->remove_detach(this);
	options_repo_ = nullptr;
}

template <typename C, typename T>
options_repository* parser<C, T>::release_options() {
	options_repository* repo = options_repo_;
	unbind_options();
	return repo;
}

template <typename C, typename T>
void parser<C, T>::reset_indexes() {
	// A copy, because the move of a dense table allocates in noexcept.
	auto reset = [](auto& c) {
		const std::decay_t<decltype(c)> empty;
		c = empty;
	};
	reset(groups_), reset(done_nts_), reset(suffix_max_), reset(possible_conj_),
		reset(negation_hits_),
		reset(parked_next_), reset(fromS),
		reset(waiting_), reset(live_count), reset(live_items),
		reset(gcready), reset(sorted_citem), reset(rsorted_citem),
		reset(complete_memo), reset(dyn_child_span), reset(S),
		reset(predictions_by_first), reset(rest_fits_),
		reset(regular_done_), reset(long_looks_), reset(direct_walks_);
	// with no verdict, the next direct build derives its tables again
	direct_ok_.clear();
	for (direct_class& dc : direct_classes_) reset(dc.child);
	{
		const std::decay_t<decltype(packed_)> empty;
		packed_ = empty;
	}
	snapshot_.clear(), revisit_.clear(), possible_nt_.clear(),
		cache.clear(), open_nt_.clear(), open_nts_.clear(),
		dead_rules.clear(), bin_tnt.clear();
	// the kept LR(0) automata hold dense tables too
	lr0_.reset(), lr0_reject_.reset(), detail::drop_container(lr0_automata_);
}

template <typename C, typename T>
void parser<C, T>::ensure_chart_rows(size_t rows) {
	detail::grow_by_copy(S, rows);
}

template <typename C, typename T>
void parser<C, T>::prepare()
{
	// a pair rejected here would confirm on the child's own completion,
	// confirming every prefix; a misused caller still hits the assert
	for (auto it = this->o.dynamic_grow_nts.begin();
		it != this->o.dynamic_grow_nts.end();)
		if (it->first == it->second) {
			DBG(assert(it->first != it->second);)
			it = this->o.dynamic_grow_nts.erase(it);
		} else ++it;
	std::set<size_t> grow_children;
	for (const auto& [p, c] : this->o.dynamic_grow_nts)
		grow_children.insert(c);
	if (!grow_children.empty()) g.exclude_from_char_classes(grow_children);
	for (size_t p = 0; p < g.size(); p++)
		if (g.conjunctive(p)) { any_conj = true; break; }
	for (size_t p = 0; p < g.size() && !any_neg; p++)
		for (const lits<C, T>& cj : g[p]) any_neg = any_neg || cj.neg;
}
template <typename C, typename T>
std::basic_string<C> parser<C, T>::get_fresh_tnt() {
	static std::basic_string<C> prefix = { '_','_','B','_' };
	return prefix + from_str<C>(std::to_string(tid++));
}
template <typename C, typename T>
lit<C, T> parser<C, T>::get_lit(const item& i) const {
	return g[i.prod][i.con][i.dot];
}
template <typename C, typename T>
lit<C, T> parser<C, T>::get_nt(const item& i) const { return g(i.prod); }
template <typename C, typename T>
bool parser<C, T>::nullable(const item& i) const {
	return i.dot < n_literals(i) && g.nullable(get_lit(i));
}
template <typename C, typename T>
void parser<C, T>::gc_count(const item& i) {
	if (!po.enable_gc || !live_items.insert(i).second) return;
	MC(count(cnt.gc_live_counts);)
	++live_count[{ get_nt(i).n(), i.from }];
	MC(maks(cnt.gc_live_size_peak, live_items.size());)
}
template <typename C, typename T>
void parser<C, T>::gc_uncount(const item& i) {
	if (!po.enable_gc || !live_items.erase(i)) return;
	MC(count(cnt.gc_live_uncounts);)
	rule_key key{ get_nt(i).n(), i.from };
	auto it = live_count.find(key);
	if (--it->second == 0) live_count.erase(it), dead_rules.push_back(key);
}
// A count can fall to zero and rise again inside a position, so a rule is
// dead only when its count is still zero at the end of the position.
template <typename C, typename T>
void parser<C, T>::gc_free_dead_rules() {
	while (!dead_rules.empty()) {
		auto [nt, from] = dead_rules.back();
		dead_rules.pop_back();
		if (live_count.contains({ nt, from }) || from >= cache.size())
			continue;
		MC(count(cnt.gc_dead_rules);)
		const auto& v = cache[from];
		const auto [lo, hi] = waiters_of(v, nt);
		for (size_t k = lo; k != hi; ++k) {
			const wait_entry& e = v[k];
			if (dead(e)) continue;
			MC(count(cnt.gc_dead_waiters);)
			gcready.insert(e.it);
			gc_uncount(e.it);
		}
	}
}
template <typename C, typename T>
std::pair<typename parser<C, T>::container_iter, bool>
	parser<C, T>::add(container_t& t, const item& i)
{
	//DBGP(print(std::cout <<" +  trying to add\t\t\t", i) <<"\n";)
	auto& cont = S[i.set];
	if (auto sit = cont.find(i); sit != cont.end())
		return { sit, false };
	auto [it, inserted] = t.insert(i);
	if (!inserted) return { it, false };
	const auto pos = std::distance(t.begin(), it);
	if (nullable(*it)) {
		item j(it->set, it->prod, it->con, it->from, it->dot + 1);
		// j shares i's set: the dot only skips a nullable literal, so
		// nothing has advanced past a child yet. Carry the entries onto
		// j without firing, the rule predict() follows for the same
		// reason.
		if (!o.dynamic_grow_nts.empty() && !dyn_child_span.empty()) {
			auto ann = dyn_child_span.find(*it);
			if (ann != dyn_child_span.end())
				merge_dyn_child_span(j, ann->second);
		}
		if (add(t, j).second) {
			DBGP(print(std::cout <<
				" +  adding to t from nullable\t\t", j) <<"\n";)
		}
	}
	return { std::next(t.begin(), pos), true };
}
template <typename C, typename T>
size_t parser<C, T>::n_literals(const item& i) const {
	return g[i.prod][i.con].size();
}
template <typename C, typename T>
std::map<std::tuple<size_t, size_t, size_t>, typename parser<C, T>::item>
	parser<C, T>::conj_items(size_t set) const
{
	// The largest dot decides: a completed item has it, and else the line
	// names the point where the conjunct stopped.
	std::map<std::tuple<size_t, size_t, size_t>, item> best;
	for (const item& x : S[set]) {
		if (!g.conjunctive(x.prod)) continue;
		auto [it, added] = best.try_emplace({ x.prod, x.con, x.from }, x);
		if (!added && it->second < x) it->second = x;
	}
	return best;
}
template <typename C, typename T>
bool parser<C, T>::completed(const item& i) const {
	return n_literals(i) == i.dot;
}
template <typename C, typename T>
bool parser<C, T>::negative(const item& i) const {
	return g[i.prod][i.con].neg;
}
template <typename C, typename T>
template <typename R>
std::map<size_t, size_t> parser<C, T>::lead_conjuncts(const R& items,
	size_t nt, size_t from, size_t set) const
{
	std::map<size_t, size_t> leads;
	for (const item& i : items) {
		if (i.from != from || i.set != set || !completed(i)
			|| negative(i) || !g.conjunctive(i.prod)
			|| g(i.prod).n() != nt) continue;
		auto [it, added] = leads.emplace(i.prod, i.con);
		if (!added && i.con < it->second) it->second = i.con;
	}
	return leads;
}
template <typename C, typename T>
bool parser<C, T>::gives_children(const std::map<size_t, size_t>& leads,
	const item& i) const
{
	auto it = leads.find(i.prod);
	return it == leads.end() || it->second == i.con;
}

// waiting items of one position; the nt id groups them by symbol
template <typename C, typename T>
void parser<C, T>::cache_insert(size_t nt, size_t pos, const item& i) {
	if (!waiting_.insert(i).second) return;
	if (cache.size() <= pos) cache.resize(pos + 1);
	DBG(assert(pos == pos_);)
	auto& v = cache[pos];
	v.push_back(wait_entry{ static_cast<uint32_t>(nt), i });
	if (open_nt_.size() <= nt) open_nt_.resize(nt + 1);
	auto& w = open_nt_[nt];
	if (w.empty()) open_nts_.push_back(static_cast<uint32_t>(nt));
	w.push_back(static_cast<uint32_t>(v.size() - 1));
}
// Erasing tombstones the entry: moving it would break complete_memo.
template <typename C, typename T>
void parser<C, T>::cache_erase(size_t nt, size_t pos, const item& i) {
	DBG(assert(pos != pos_ || open_nts_.empty());)
	if (pos >= cache.size()) return;
	waiting_.erase(i);
	auto& v = cache[pos];
	const auto [lo, hi] = waiters_of(v, nt);
	for (size_t k = lo; k != hi; ++k)
		if (v[k].it == i) { v[k].it.dot = dead_wait; return; }
}
// The copy keeps the order of the waiters of one nonterminal, so complete()
// visits them in the same order. A failed reserve throws, and no sort or fit
// hides a failed allocation.
template <typename C, typename T>
void parser<C, T>::close_waiters(size_t n) {
	if (open_nts_.empty() || n >= cache.size()) {
		clear_open_waiters();
		return;
	}
	std::sort(open_nts_.begin(), open_nts_.end());
	auto& v = cache[n];
	std::vector<wait_entry> sorted;
	sorted.reserve(v.size());
	for (uint32_t nt : open_nts_)
		for (uint32_t k : open_nt_[nt]) sorted.push_back(v[k]);
	v.swap(sorted);
	clear_open_waiters();
}
template <typename C, typename T>
void parser<C, T>::clear_open_waiters() {
	for (uint32_t nt : open_nts_) open_nt_[nt].clear();
	open_nts_.clear();
}
template <typename C, typename T>
std::pair<size_t, size_t> parser<C, T>::waiters_of(
	const std::vector<wait_entry>& v, size_t nt)
{
	const auto lo = std::partition_point(v.begin(), v.end(),
		[nt](const wait_entry& e) { return e.nt < nt; });
	const auto hi = std::partition_point(lo, v.end(),
		[nt](const wait_entry& e) { return e.nt == nt; });
	return { static_cast<size_t>(lo - v.begin()),
		static_cast<size_t>(hi - v.begin()) };
}

template <typename C, typename T>
bool parser<C, T>::divert(const item& x) {
	// a scanned conjunct ends at the next position, where its group is
	if (x.set != pos_) return parked_next_.insert(x), true;
	// a prefix match stays true for each later end of the span
	if (g.negation_prefix(x.prod, x.con))
		negation_hits_.insert(hit_key(x.prod, x.con, x.from));
	auto [it, fresh] = groups_.try_emplace({ x.prod, x.from });
	conj_group& grp = it->second;
	// the empty span does not depend on the input
	if (fresh && x.from == pos_) grp.value = conjuncts_empty_here(x.prod)
		? conj_value::yes : conj_value::no;
	// a negated conjunct that matches the span fails it at once, so a
	// negation open since an early position costs no solver run here
	if (grp.value == conj_value::unknown && negative(x)) {
		MC(count(cnt.conjunction_failures);)
		MC(count_head(cnt.head_conjunction_failures, x.prod);)
		grp.value = conj_value::no;
		for (const item& y : grp.items) gc_uncount(y);
		grp.items.clear();
	}
	if (grp.value == conj_value::yes) {
		DBG(assert(!negative(x));)
		return false;
	}
	if (grp.value == conj_value::no) return gc_uncount(x), true;
	// a parked conjunct keeps its rule alive, so gc keeps the waiters
	// the solver reads
	gc_count(x);
	if (std::find(grp.items.begin(), grp.items.end(), x)
		== grp.items.end()) grp.items.push_back(x);
	return true;
}
// The empty span depends on the input only through a lookahead.
template <typename C, typename T>
bool parser<C, T>::empty_here(const lit<C, T>& l) const {
	return empty_here(l, nullptr);
}
template <typename C, typename T>
bool parser<C, T>::empty_here(const lit<C, T>& l,
	const std::map<size_t, bool>* lookaround_work) const
{
	if (l.nt() && g.is_lookahead_fn(l.n()))
		return look_holds(l.n(), pos_, pos_ch_, pos_at_end_);
	if (g.nullable(l)) return true;
	if (!l.nt() || !g.lookaround_nullable(l.n())) return false;
	if (lookaround_work) {
		auto it = lookaround_work->find(l.n());
		return it != lookaround_work->end() && it->second;
	}
	return lookaround_empty_here(l.n());
}
template <typename C, typename T>
bool parser<C, T>::lookaround_empty_here(size_t n) const {
	if (empty_memo_pos_ != pos_) empty_memo_.clear(), empty_memo_pos_ = pos_;
	if (auto it = empty_memo_.find(n); it != empty_memo_.end())
		return it->second;
	std::map<size_t, bool> work;
	for (size_t nt : g.lookaround_nullables()) work[nt] = false;
	const auto& comp = g.lookaround_components_;
	const auto& members = g.lookaround_component_members_;
	// Edges point to dependencies. Kosaraju numbers their components last.
	for (size_t c = members.size(); c-- > 0; ) {
		bool changed = true;
		while (changed) {
			changed = false;
			for (size_t nt : members[c]) {
				if (work[nt]) continue;
				for (size_t p : g.prod_ids_of_literal(g.nt(nt)))
					if (conjuncts_empty_here(p, &work, &comp)) {
						work[nt] = true;
						changed = true;
						break;
					}
			}
		}
	}
	for (const auto& [nt, empty] : work) empty_memo_[nt] = empty;
	return empty_memo_[n];
}
template <typename C, typename T>
bool parser<C, T>::conjuncts_empty_here(size_t p) const {
	const size_t head = g(p).n();
	if (g.lookaround_nullable(head)) {
		lookaround_empty_here(head);
		return conjuncts_empty_here(p, &empty_memo_, &g.lookaround_components_);
	}
	return conjuncts_empty_here(p, nullptr);
}
template <typename C, typename T>
bool parser<C, T>::conjuncts_empty_here(size_t p,
	const std::map<size_t, bool>* lookaround_work,
	const std::vector<size_t>* comp) const
{
	for (const lits<C, T>& a : g[p]) {
		// A negated dependency inside this component cannot match empty.
		if (comp && a.neg && std::any_of(a.begin(), a.end(),
			[&](const auto& l) {
				return l.nt() && lookaround_work->contains(l.n())
					&& !g.nullable(l) && !g.is_lookahead_fn(l.n())
					&& (*comp)[l.n()] == (*comp)[g(p).n()];
			})) return false;
		bool empty = true;
		for (const lit<C, T>& l : a)
			if (!empty_here(l, lookaround_work)) { empty = false; break; }
		if (empty == a.neg) return false;
	}
	return true;
}
template <typename C, typename T>
bool parser<C, T>::possible(size_t nt) const {
	return nt < possible_nt_.size() && possible_nt_[nt];
}
template <typename C, typename T>
typename parser<C, T>::conj_value parser<C, T>::group_value(size_t p,
	size_t from, const conj_group* grp) const
{
	conj_value v = conj_value::yes;
	for (size_t c = 0; c != g.n_conjs(p); ++c) {
		const auto& conj = g[p][c];
		const bool one_nt = conj.size() == 1 && conj[0].nt();
		conj_value s = conj_value::no;
		if (const auto* t = g.suffix_of(p, c)) s = suffix_value(*t, from);
		else if ((grp && std::any_of(grp->items.begin(), grp->items.end(),
				[c](const item& x) { return x.con == c; }))
			|| (one_nt && done_nts_.contains({ conj[0].n(), from }))
			|| (g.negation_prefix(p, c)
				&& negation_hits_.contains(hit_key(p, c, from))))
			s = conj_value::yes;
		else if (possible_conj_.contains({ p, c })
			|| (one_nt && possible(conj[0].n())))
			s = conj_value::unknown;
		if (conj.neg && s != conj_value::unknown)
			s = s == conj_value::yes ? conj_value::no : conj_value::yes;
		if (s == conj_value::no) return s;
		if (s == conj_value::unknown) v = s;
	}
	return v;
}
// The solver decides the larger starts first, so only the probe that starts
// at from can still end here.
template <typename C, typename T>
typename parser<C, T>::conj_value parser<C, T>::suffix_value(
	const typename grammar<C, T>::suffix_test& t, size_t from) const
{
	if (from < suffix_floor_) return conj_value::no;
	const bool hit = t.optional() ? done_nts_.contains({ t.probe, from })
			|| suffix_hit(t.qualified, from + 1)
		: suffix_hit(t.probe, from);
	return hit ? conj_value::yes : possible(t.probe) ? conj_value::unknown
		: conj_value::no;
}
template <typename C, typename T>
void parser<C, T>::open_suffix(const item& x) {
	const auto* t = g.suffix_of(x.prod, x.con);
	if (!t) return;
	const auto& ts = g.suffix_tests();
	if (suffix_open_.size() != ts.size()) suffix_open_.assign(ts.size(), false);
	suffix_open_[static_cast<size_t>(t - ts.data())] = true;
	suffix_any_open_ = true;
}
template <typename C, typename T>
void parser<C, T>::reset_suffixes() {
	suffix_max_.clear(), suffix_open_.clear(), suffix_any_open_ = false;
	suffix_floor_ = 0;
}
// A probe starts where the old free head can end: after the start of a
// parent, and for the qualified probe after a boundary. The exact probe of
// the optional form starts there too, so each row keeps an item, as with R.
template <typename C, typename T>
template <typename Seed>
void parser<C, T>::seed_suffixes(size_t n, bool next, size_t& reach,
	Seed&& seed)
{
	if (!suffix_any_open_) return;
	// the old head reads each terminal up to the end of the input
	if (next) reach = std::max(reach, n + 1);
	const auto& ts = g.suffix_tests();
	auto one = [&](size_t w) {
		MC(count(cnt.suffix_seeds);)
		seed(w);
	};
	for (size_t k = 0; k != suffix_open_.size(); ++k) {
		if (!suffix_open_[k]) continue;
		one(ts[k].probe);
		if (ts[k].optional() && n && g.suffix_boundary(ts[k], pos_prev_))
			one(ts[k].qualified);
	}
}
template <typename C, typename T>
void parser<C, T>::note_done(size_t nt, size_t from) {
	done_nts_.insert({ nt, from });
	if (!g.is_suffix_probe(nt)) return;
	auto [it, fresh] = suffix_max_.try_emplace(nt, from);
	if (!fresh && it->second < from) it->second = from;
}
template <typename C, typename T>
void parser<C, T>::possible_sets(size_t from) {
	possible_sets(from, [this, from](auto&& visit) {
		if (from < cache.size())
			for (const wait_entry& e : cache[from])
				if (!dead(e)) visit(e.it, e.nt);
	});
}
// Every span inside [from, pos_] is decided, so only an item that waits at
// from, with its other literals empty, can still complete over the span.
template <typename C, typename T>
template <typename Waiters>
void parser<C, T>::possible_sets(size_t from, Waiters&& waiters) {
	possible_nt_.clear(), possible_conj_.clear(), possible_list_.clear();
	auto mark = [this](size_t nt) {
		if (possible(nt)) return false;
		if (possible_nt_.size() <= nt) possible_nt_.resize(nt + 1);
		possible_nt_[nt] = true;
		possible_list_.push_back(nt);
		return true;
	};
	auto rest_empty = [this](const item& w) {
		const auto& conj = g[w.prod][w.con];
		for (size_t k = w.dot + 1; k < conj.size(); ++k)
			if (!empty_here(conj[k])) return false;
		return true;
	};
	for (bool changed = true; changed; ) {
		changed = false;
		for (const auto& [key, grp] : groups_)
			if (key.second == from && grp.value == conj_value::unknown
				&& group_value(key.first, from, &grp)
					!= conj_value::no)
				changed |= mark(g(key.first).n());
		waiters([&](const item& w, size_t nt) {
			if (w.from != from || !possible(nt) || !rest_empty(w))
				return;
			if (!g.conjunctive(w.prod)) {
				changed |= mark(g(w.prod).n());
				return;
			}
			changed |= possible_conj_.insert({ w.prod, w.con }).second;
			auto it = groups_.find({ w.prod, from });
			const conj_group* grp = it == groups_.end() ? nullptr
				: &it->second;
			if (grp && grp->value == conj_value::no) return;
			if (group_value(w.prod, from, grp) != conj_value::no)
				changed |= mark(g(w.prod).n());
		});
	}
}
template <typename C, typename T>
void parser<C, T>::decide_spans(container_t& t) {
	decide_spans([this](size_t from) { possible_sets(from); },
		[&t](const item& x) { t.insert(x); },
		[this](const item& x) { gc_uncount(x); });
}
// Each span is decided once. A span of a higher start is shorter, so it is
// decided first, and a group never changes its value after it.
template <typename C, typename T>
template <typename Possible, typename Accept, typename Reject>
void parser<C, T>::decide_spans(Possible&& possible_at, Accept&& accept,
	Reject&& reject)
{
	bool drop_cycle = false;
	for (;;) {
		size_t from = SIZE_MAX;
		for (const auto& [key, grp] : groups_)
			if (grp.value == conj_value::unknown
				&& (from == SIZE_MAX || key.second > from))
				from = key.second;
		if (from == SIZE_MAX) return;
		MC(count(cnt.conjunction_attempts);)
		possible_at(from);
		bool changed = false, accepted = false;
		for (auto& [key, grp] : groups_) {
			if (key.second != from || grp.value != conj_value::unknown)
				continue;
			MC(count_head(cnt.head_conjunction_attempts, key.first);)
			conj_value v = group_value(key.first, from, &grp);
			if (v == conj_value::unknown) {
				if (!drop_cycle) continue;
				v = conj_value::no;
			}
			grp.value = v, changed = true;
			if (v == conj_value::yes) {
				for (const item& x : grp.items) accept(x);
				accepted = true;
			} else {
				MC(count(cnt.conjunction_failures);)
				MC(count_head(cnt.head_conjunction_failures, key.first);)
				for (const item& x : grp.items) reject(x);
			}
			grp.items.clear();
		}
		if (accepted) return;
		drop_cycle = false;
		if (changed) continue;
		// The parse is rejected already, and its error report reads each
		// row, so a cycle of the report run only rejects its groups.
		if (error_replay_) { drop_cycle = true; continue; }
		cycle_ = { true, from, pos_, cycle_members(from) };
		return;
	}
}
#ifdef TAU_PARSER_MEASURE_COUNTERS
template <typename C, typename T>
void parser<C, T>::flush_head_counters(idni::diagnostics::report::key name,
	const std::vector<size_t>& by_head)
{
	std::vector<size_t> heads;
	for (size_t h = 0; h != by_head.size(); ++h)
		if (by_head[h]) heads.push_back(h);
	if (heads.empty()) return;
	const auto top = heads.begin() + static_cast<std::ptrdiff_t>(
		std::min(heads.size(), measure_counters_heads));
	std::partial_sort(heads.begin(), top, heads.end(),
		[&by_head](size_t a, size_t b) {
			return by_head[a] != by_head[b] ? by_head[a] > by_head[b]
				: a < b;
		});
	auto _ = report_.open(name, idni::diagnostics::code::info_scope);
	for (auto it = heads.begin(); it != top; ++it)
		report_.count(g.nt(*it).to_std_string(), by_head[*it]);
}
#endif
template <typename C, typename T>
std::string parser<C, T>::cycle_members(size_t from) const {
	// a step from a head to a literal that can match the whole span
	std::vector<size_t> dense_to_nt;
	dense_to_nt.reserve(possible_nt_.size());
	std::vector<size_t> nt_to_dense(possible_nt_.size(), SIZE_MAX);
	for (size_t h = 0; h != possible_nt_.size(); ++h) {
		if (!possible_nt_[h]) continue;
		nt_to_dense[h] = dense_to_nt.size();
		dense_to_nt.push_back(h);
	}
	std::vector<std::vector<graph_edge>> out(dense_to_nt.size());
	for (size_t u = 0; u != dense_to_nt.size(); ++u) {
		const size_t h = dense_to_nt[u];
		auto& es = out[u];
		for (size_t p : g.prod_ids_of_literal(g.nt(h)))
			for (const auto& conj : g[p])
				for (size_t k = 0; k != conj.size(); ++k)
					if (conj[k].nt() && possible(conj[k].n())
						&& g.nullable_except(conj, k))
						es.push_back(
							{ nt_to_dense[conj[k].n()], conj.neg });
	}
	const std::vector<size_t> comp = components(out);
	const std::vector<bool> cyclic = negated_cycles(out, comp);
	std::set<size_t> members;
	std::set<std::string> heads;
	for (const auto& [key, grp] : groups_) {
		if (key.second != from || grp.value != conj_value::unknown)
			continue;
		const size_t h = g(key.first).n();
		heads.insert(g(key.first).to_std_string());
		if (h >= nt_to_dense.size()) continue;
		const size_t u = nt_to_dense[h];
		if (u == SIZE_MAX || u >= comp.size()) continue;
		if (comp[u] < cyclic.size() && cyclic[comp[u]]) members.insert(h);
	}
	std::string members_list = g.nonterminal_name_list(members);
	if (!members_list.empty()) return members_list;
	std::string r;
	for (const auto& name : heads) r += (r.empty() ? "" : ", ") + name;
	return r;
}
template <typename C, typename T>
void parser<C, T>::confirm_dynamic_parent(const item& x) {
	if (o.dynamic_grow_nts.empty()) return;
	lit<C, T> h = get_nt(x);
	if (!h.nt()) return;
	// x's own head is a parent for some pair; mark each of its
	// registered children's spans confirmed. Growing happens earlier,
	// on propagation past a child (complete()/scan()), not here.
	auto lo = o.dynamic_grow_nts.lower_bound({ h.n(), 0 });
	if (lo == o.dynamic_grow_nts.end() || lo->first != h.n()) return;
	auto ann = dyn_child_span.find(x);
	if (ann == dyn_child_span.end()) return;
	for (const auto& e : ann->second) {
		if (!o.dynamic_grow_nts.count({ h.n(), e.child_nt })) continue;
		g.confirm_dynamic(h.n(), g.nt(e.child_nt),
			in_->get_terminals(e.from, e.to));
	}
}
template <typename C, typename T>
void parser<C, T>::complete(const item& i, container_t& t) {
	MC(count(cnt.complete_calls);)
	DBGP(std::cout << "    completing\n";)
	if (add(t, i).second) {
		DBGP(print(std::cout << TC.MAGENTA() <<
			" +  adding to t1 \t\t\t", i) << TC.CLEAR() <<
			"\n";)
	}
	// a conjunct reaches this point only when its group is accepted
	if (!negative(i)) confirm_dynamic_parent(i);
	//const container_t& cont = S[i.from];
	auto smbl = get_nt(i);
	if (any_conj && smbl.nt()) note_done(smbl.n(), i.from);
	if (i.from < seed_end_) seed_waiters(i.from);
	if (i.from >= cache.size()) return;
	const std::vector<wait_entry>& vec = cache[i.from];
	const std::vector<uint32_t>* open = nullptr;
	size_t lo = 0, hi = 0;
	if (i.from == pos_) {
		if (smbl.n() >= open_nt_.size()) return;
		open = &open_nt_[smbl.n()];
		hi = open->size();
	} else {
		const auto range = waiters_of(vec, smbl.n());
		lo = range.first, hi = range.second;
	}
	if (lo == hi) return;
	// per-item memoization: only iterate wait entries new since last call
	size_t& last_idx = complete_memo[i];
	if (last_idx >= hi) return;
	const size_t start_idx = std::max(last_idx, lo);
	last_idx = hi;
	// i's own head (smbl) is what just completed. Whether a given
	// predictor gets i's span depends on that predictor's own head:
	// only the pair's registered parent does, so the pair lookup below
	// runs per predictor; this only screens whether smbl is EVER a
	// registered child, so an unused hook still costs nothing.
	bool smbl_is_dyn_child = !o.dynamic_grow_nts.empty() && smbl.nt() &&
		dyn_child_ids.count(smbl.n());
	// The start set of a scanned end is closed, so it has every waiter.
	const bool filter = po.regular_end_filter && i.from < i.set
		&& i.set == pos_ && smbl.nt() && regular_leaf(smbl.n())
		&& i.prod == regular_scan_[smbl.n()].prod
		&& o.dynamic_grow_nts.empty() && !o.binarize;
	bool waited = false, advanced = false;
	for (size_t k = start_idx; k < hi; k++) {
		const wait_entry& we = vec[open ? (*open)[k] : k];
		if (dead(we)) continue;
		const auto* it = &we.it;
		if (n_literals(*it) <= it->dot) continue;
		DBGP(print(std::cout << " ?  checking \t\t\t\t", *it) << "\n";)
		item j(*it); ++j.dot, j.set = i.set;
		if (filter) {
			waited = true;
			if (!end_can_advance(j)) {
				MC(count(cnt.regular_end_dropped);)
				continue;
			}
			advanced = true;
			MC(count(cnt.regular_end_kept);)
		}
		// a character class completes once, so its waiter is spent
		if (po.enable_gc && g.is_cc_fn(smbl.n()))
			gcready.insert(*it), gc_uncount(*it);
		if (!o.dynamic_grow_nts.empty()) {
			auto ann = dyn_child_span.find(*it);
			bool inherits = ann != dyn_child_span.end();
			// i is this predictor's registered child only when the pair
			// (predictor's own head, smbl) is registered: a left-recursive
			// predictor sharing the child's own head is not its parent.
			bool i_is_dyn_child = smbl_is_dyn_child &&
				o.dynamic_grow_nts.count({ get_nt(*it).n(), smbl.n() });
			if (i_is_dyn_child || inherits) {
				std::vector<dyn_child_entry> entries =
					inherits ? ann->second
						: std::vector<dyn_child_entry>{};
				if (i_is_dyn_child)
					entries.push_back(
						{ smbl.n(), i.from, i.set });
				// grow: j is the parent making progress past a
				// child's span, the moment j's position leaves it
				// strictly behind. Precondition: the parent's
				// production requires at least one consumed
				// terminal after the child, so j.set moves past
				// the child's end instead of stopping there.
				for (auto& e : entries) {
					if (e.fired || !(e.to < j.set)) continue;
					e.fired = true;
					MC(count(cnt.dynamic_grow_calls);)
					fire_dynamic_grow(get_nt(*it).n(), e.child_nt,
						e.from, e.to);
				}
				merge_dyn_child_span(j, entries);
			}
		}
		//DBGP(std::cout << "neg: " << g[it->prod][it->con].neg << "\n";)
		// j is parent of i, but with next non-terminal advanced
		if (add(t, j).second) {
			DBGP(print(std::cout << TC.MAGENTA() <<
				" +  adding to t2 \t\t\t", j) << TC.CLEAR() << "\n";)
		}
	}
	MC(if (waited && !advanced) count(cnt.regular_end_drops);)
	(void) waited, (void) advanced;
	//gcready.insert(i);
}
template <typename C, typename T>
bool parser<C, T>::end_can_advance(const item& j) {
	const size_t k = pos_at_end_ ? SIZE_MAX : g.first_char_index(pos_ch_);
	// The memo holds no position, no end of the input and no grow hook.
	if (!po.first_sets || k >= 256 || j.con >= 1 << 12 || j.dot >= 1 << 12
		|| (o.on_dynamic_grow && !o.dynamic_grow_nts.empty()))
		return first_can_match(j.prod, j.con, j.set, pos_ch_,
			pos_at_end_, j.dot);
	const std::uint64_t key = std::uint64_t(j.prod) << 32
		| std::uint64_t(j.con) << 20 | std::uint64_t(j.dot) << 8 | k;
	auto [it, fresh] = rest_fits_.try_emplace(key);
	if (fresh) it->second = first_fit_of(j.prod, j.con, pos_ch_, j.dot);
	return it->second == first_fit::yes
		|| (it->second == first_fit::at_position && first_can_match(
			j.prod, j.con, j.set, pos_ch_, pos_at_end_, j.dot));
}
template <typename C, typename T>
bool parser<C, T>::look_holds(size_t nt, size_t pos, T ch, bool at_end)
	const
{
	if (g.nt_kinds(nt) & (g.long_lookahead_kind | g.rejected_lookahead_kind))
		return long_look_holds(nt, pos);
	const T prev = pos == pos_ ? pos_prev_ : in_->prev(pos);
	return g.lookahead_holds(nt, ch, at_end, prev, in_->at_start(pos));
}
template <typename C, typename T>
bool parser<C, T>::long_look_holds(size_t nt, size_t pos) const {
	namespace ps = idni::parser_strings;
	auto fail = [this](std::string_view message, const std::string& name) {
		if (!look_failed_) report_.error(
			idni::diagnostics::code::internal_error, message,
			{{ ps::label::name, name }});
		look_failed_ = true;
		return false;
	};
	// a guard change after the load can reject the argument
	if (auto it = g.lookahead_rejects_.find(nt);
		it != g.lookahead_rejects_.end())
			return fail(ps::messages::lookahead_rejected,
				g.lookaround_form(nt) + ": " + it->second);
	const std::uint64_t key = std::uint64_t(nt) << 32 | pos;
	if (auto it = long_looks_.find(key); it != long_looks_.end())
		return it->second;
	const size_t r = g.long_lookaheads_.at(nt);
	const regular_match_result m = regular_walk(*in_, r, pos,
		regular_stop::first_end, g.nt(r));
	// the load accepts only an argument with a DFA match
	if (!m.scanned) return fail(ps::messages::long_lookahead_no_dfa,
		to_std_string(g.nts.get(r)));
	const bool ahead = g.cc_fns.lookaheads.at(nt) == lookahead::ahead;
	const bool holds = m.end.has_value() == ahead;
	long_looks_.emplace(key, holds);
	return holds;
}
template <typename C, typename T>
bool parser<C, T>::first_can_match(size_t p, size_t c, size_t pos, T ch,
	bool at_end, size_t from) const
{
	const auto& conj = g[p][c];
	// A grow hook can change later predictions through its side effects.
	if (!po.first_sets || (o.on_dynamic_grow && !o.dynamic_grow_nts.empty())) {
		if (conj.size() <= from) return true;
		const lit<C, T>& l = conj[from];
		if (l.is_null()) return true;
		if (!l.nt()) return !at_end && l.t() == ch;
		const uint8_t kind = g.nt_kinds(l.n());
		if (!(kind & g.cc_kind)) return true;
		if (kind & g.eof_kind) return at_end;
		if (kind & g.lookahead_kind)
			return look_holds(l.n(), pos, ch, at_end);
		return !at_end && !g.char_class_check(l, ch);
	}
	for (size_t x = from; x < conj.size(); ++x) {
		const lit<C, T>& l = conj[x];
		if (l.is_null()) continue;
		if (!l.nt()) return !at_end && l.t() == ch;
		const uint8_t kind = g.nt_kinds(l.n());
		if (kind & g.lookahead_kind) {
			if (!look_holds(l.n(), pos, ch, at_end)) return false;
			continue;
		}
		if (kind & g.eof_kind) {
			if (!at_end) return false;
			continue;
		}
		if (kind & g.cc_kind)
			return !at_end && !g.char_class_check(l, ch);
		const auto& sets = first_sets();
		if (l.n() >= sets.size()) return true;
		const auto& s = sets[l.n()];
		const size_t k = g.first_char_index(ch);
		if (s.unknown || (!at_end && (k == SIZE_MAX || s.chars[k])))
			return true;
		if (!s.can_be_empty) return false;
	}
	return true;
}
template <typename C, typename T>
typename parser<C, T>::first_fit parser<C, T>::first_fit_of(size_t p,
	size_t c, T ch, size_t from) const
{
	const auto& conj = g[p][c];
	for (size_t x = from; x < conj.size(); ++x) {
		const lit<C, T>& l = conj[x];
		if (l.is_null()) continue;
		if (!l.nt()) return l.t() == ch ? first_fit::yes : first_fit::no;
		const uint8_t kind = g.nt_kinds(l.n());
		if (kind & g.lookahead_kind) return first_fit::at_position;
		if (kind & g.eof_kind) return first_fit::no;
		if (kind & g.cc_kind) return g.char_class_check(l, ch)
			? first_fit::no : first_fit::yes;
		const auto& sets = first_sets();
		if (l.n() >= sets.size()) return first_fit::yes;
		const auto& s = sets[l.n()];
		const size_t k = g.first_char_index(ch);
		if (s.unknown || k == SIZE_MAX || s.chars[k]) return first_fit::yes;
		if (!s.can_be_empty) return first_fit::no;
	}
	return first_fit::yes;
}
template <typename C, typename T>
const std::vector<typename parser<C, T>::predict_entry>&
	parser<C, T>::predict_candidates(size_t nt, T ch)
{
	auto [it, fresh] = predictions_by_first.try_emplace(
		nt * 256 + g.first_char_index(ch));
	if (fresh)
		for (size_t p : g.prod_ids_of_literal(g.nt(nt)))
			for (size_t c = 0; c != g.n_conjs(p); ++c) {
				const first_fit f = first_fit_of(p, c, ch);
				if (f == first_fit::no) continue;
				DBG(assert(p <= UINT32_MAX && c <= UINT16_MAX);)
				it->second.push_back({ static_cast<uint32_t>(p),
					static_cast<uint16_t>(c),
					f == first_fit::at_position });
			}
	return it->second;
}
template <typename C, typename T>
void parser<C, T>::regular_scan_init(const lit<C, T>& start_lit) {
	regular_scan_.clear(), regular_done_.clear(), long_looks_.clear();
	// A span is a part of a parse from the start of the parent, so its
	// rules and their longest-end proofs come from that start.
	if (!span_root_) regular_start_ = start_lit;
	// a grown rule changes the language, and the forest has no leaf rule
	if (!g.opt().regular_scan || !po.regular_scan
		|| !o.dynamic_grow_nts.empty()
		|| po.tree_path != parse_tree_path::bintree_path) return;
	// A span parse scans only a rule that its build makes one leaf, so the
	// item engine still gives each other node of the span tree.
	const shaping_options* leaf = po.build_shaping;
	if (span_root_ && (!leaf || !g.opt().auto_disambiguate)) return;
	MC(const size_t analyses = g.regular_analyses();)
	auto& ri = g.regular(regular_start_);
	MC(count(cnt.regular_analyses, g.regular_analyses() - analyses);)
	const std::vector<bool>& fixed = g.regular_dfa_rules(regular_start_);
	auto scan = [&](size_t nt, auto e) {
		// the parser scans a class itself
		if ((start_lit.nt() && nt == start_lit.n()) || g.nt_kinds(nt)
			|| g.opt().regular_except.contains(nt)) return;
		if (e == ri.store.all() || !fixed[nt]) return;
		auto& d = ri.store.automaton(e);
		if (regular_scan_.size() <= nt) regular_scan_.resize(nt + 1);
		const std::uint8_t longest = !po.regular_longest_end ? 2
			: ri.longest.contains(nt) ? 1 : ri.undecided.contains(nt) ? 0 : 2;
		const auto l = ri.live.find(nt);
		regular_scan_[nt] = { &d, l == ri.live.end() || l->second == e
				? nullptr : &ri.store.automaton(l->second),
			g.regular_leaf_production(nt), false, longest };
		MC(if (longest == 1) count(cnt.regular_longest_rules);)
	};
	if (!span_root_) {
		for (const auto& [nt, e] : ri.exprs) scan(nt, e);
		return;
	}
	for (size_t nt : leaf->to_trim_children)
		if (const auto it = ri.exprs.find(nt); it != ri.exprs.end()
			&& !g.opt().nodisambig_list.contains(nt)
			&& !is_ebnf_helper(pnode(g.nt(nt), { 0, 0 })))
				scan(nt, it->second);
}

template <typename C, typename T>
template <typename Ends>
void parser<C, T>::keep_longest_end(size_t nt, regular_scan_entry& r,
	Ends& ends)
{
	if (!r.longest) {
		r.longest = g.regular_longest(regular_start_, nt) ? 1 : 2;
		MC(if (r.longest == 1) count(cnt.regular_longest_rules);)
	}
	// After a shorter end, a conjunct of the next rule keeps its items alive
	// alone, so the window replay of a conjunction grammar keeps each end.
	if (error_window_ && any_conj) return;
	if (r.longest == 1 && ends.size() > 1) {
		MC(count(cnt.regular_longest_dropped, ends.size() - 1);)
		ends.erase(ends.begin(), ends.end() - 1);
	}
}
// The scans of a run start in the order of the positions, so the spans stay
// sorted. A span that ends 3 sets before a scan start never holds the window.
template <typename C, typename T>
void parser<C, T>::note_scan_span(size_t from, size_t steps, bool ended) {
	// The terminal that stops a scan stops the items inside it too, unless
	// the input ends first.
	const size_t read = ended ? steps + 1 : steps;
	if (read < 3) return;
	const size_t to = from + read - 2;
	if (error_window_ && from < error_window_ && to >= error_window_)
		window_missed_ = true;
	if (!scan_spans_.empty() && from <= scan_spans_.back().second) {
		auto& last = scan_spans_.back();
		last.second = std::max(last.second, to);
		return;
	}
	size_t old = 0;
	while (old != scan_spans_.size() && scan_spans_[old].second + 2 < from)
		++old;
	scan_spans_.erase(scan_spans_.begin(),
		scan_spans_.begin() + static_cast<std::ptrdiff_t>(old));
	scan_spans_.push_back({ from, to });
}
// The error report reads the last set with an item and the set before it.
// The item engine has items inside a scanned span, so a window in a span
// starts with the span.
template <typename C, typename T>
size_t parser<C, T>::error_window_of(size_t reach) const {
	size_t w = reach > 2 ? reach - 2 : 0;
	for (auto it = scan_spans_.rbegin(); it != scan_spans_.rend(); ++it)
		if (it->first < w && w <= it->second) w = it->first;
	return w;
}
template <typename C, typename T>
template <typename Ends>
size_t parser<C, T>::regular_ends(const regular_scan_entry& r, size_t n,
	Ends& ends, bool& universal, size_t& span, bool& ended)
{
	const std::optional<T> prev = n ? std::optional<T>(in_->tat(n - 1))
		: in_->before;
	// a span parse sees the terminal after its span, and uses no end past it
	auto reader = [this, n](std::optional<size_t>& last, bool& end) {
		end = false;
		return [this, n, &last, &end](size_t k) -> std::optional<T> {
			if (in_->tavail(n + k)) return in_->tat(n + k);
			if (!last) last = k;
			if (k == *last && in_->after) return in_->after;
			return end = true, std::nullopt;
		};
	};
	std::optional<size_t> last;
	const size_t steps = r.d->ends_from(prev, reader(last, ended),
		[&](size_t k) {
			ends.push_back(static_cast<typename Ends::value_type>(k)); },
		&universal);
	if (last) std::erase_if(ends, [&](size_t k) { return k > *last; });
	span = steps;
	if (!r.live || universal) return steps;
	std::optional<size_t> live_last;
	bool open = false;
	span = r.live->ends_from(prev, reader(live_last, ended),
		[](size_t) {}, &open);
	// a conjunct that reads each continuation holds each later set
	if (open) span = SIZE_MAX / 4, ended = false;
	return steps;
}
template <typename C, typename T>
bool parser<C, T>::regular_predict(const item& i, container_t& t) {
	const lit<C, T> parl = get_lit(i);
	if (!regular_leaf(parl.n())) return false;
	const size_t nt = parl.n(), n = i.set;
	regular_scan_entry& r = regular_scan_[nt];
	if (r.earley) return false;
	if (!regular_done_.insert(std::uint64_t(nt) << 32 | n).second) {
		cache_insert(nt, n, i);
		MC(count(cnt.regular_scan_repeats);)
		return true;
	}
	MC(count(cnt.regular_scan_runs);)
	bool universal = false, ended = false;
	size_t span = 0;
	std::vector<size_t> ends;
	[[maybe_unused]] const size_t steps = regular_ends(r, n, ends, universal, span, ended);
	MC(count(cnt.regular_scan_steps, steps);)
	// Earley handles every continuation without a scan of the whole suffix.
	if (universal) { r.earley = true; return false; }
	note_scan_span(n, span, ended);
	cache_insert(nt, n, i);
	keep_longest_end(nt, r, ends);
	for (size_t k : ends) {
		MC(count(cnt.regular_scan_ends);)
		const item j(n + k, r.prod, 0, n, 1);
		// an empty match completes in this set, as a null rule does
		if (k == 0) {
			add(t, j);
			continue;
		}
		ensure_chart_rows(n + k + 1);
		// Each future end keeps the rule alive until its completion set closes.
		if (S[n + k].insert(j).second) gc_count(j);
		chart_reach_ = std::max(chart_reach_, n + k);
		if (need_fromS) fromS[n].insert(n + k);
	}
	if (po.enable_gc && ends.empty()) dead_rules.push_back({ nt, n });
	return true;
}

template <typename C, typename T>
trefs parser<C, T>::span_trees(const pnode& n) {
	if (span_failed_) return {};
	const size_t from = n.second[0], to = n.second[1];
	std::vector<T> span;
	for (size_t p = from; p != to; ++p) span.push_back(in_->tat(p));
	const std::optional<T> before = from
		? std::optional<T>(in_->tat(from - 1)) : in_->before;
	const std::optional<T> after = in_->tavail(to)
		? std::optional<T>(in_->tat(to)) : in_->after;
	auto [cached, fresh] = span_cache_.try_emplace(
		{ n.first.n(), before, after, span });
	if (fresh) {
		if (!span_parser_) span_parser_ = std::make_unique<parser>(g, o);
		parser& sp = *span_parser_;
		// The span keeps lr0_states, because the item engine keeps a chart
		// row for each position of a long scanned span.
		parse_options spo = po;
		spo.measure = spo.measure_each_pos = spo.measure_forest
			= spo.measure_preprocess = spo.measure_scopes
			= spo.measure_counters = false;
		spo.on_recognition_end = {};
		spo.max_length = 0;
		sp.span_root_ = true;
		sp.regular_start_ = regular_start_;
		sp.span_offset_ = from;
		MC(count(cnt.regular_span_parses);)
		MC(const auto t0 = std::chrono::steady_clock::now();)
		auto r = sp.parse_span_tree(std::move(span), n.first.n(), before,
			after, spo);
		MC(if (sp.span_build_ != span_build::parsed)
			count(sp.span_build_ == span_build::direct
				? cnt.regular_span_direct
				: cnt.regular_span_direct_fallbacks);
			if (sp.span_build_ == span_build::direct && sp.span_emitted_)
				count(cnt.regular_span_emitted);)
		MC(count(cnt.regular_span_us, static_cast<size_t>(
			std::chrono::duration_cast<std::chrono::microseconds>(
				std::chrono::steady_clock::now() - t0).count()));)
		if (!r.found || r.has_error()) {
			MC(count(cnt.regular_span_failures);)
			span_failed_ = true;
			report_.error(idni::diagnostics::code::internal_error,
				messages::regular_span_failed,
				{{ label::name, to_std_string(g.nts.get(n.first.n())) },
				 { label::from, from }, { label::to, to }});
			report_.append(r.report());
			span_cache_.erase(cached);
			return {};
		}
		cached->second = { from, sp.span_result_ };
		// an __AMB__ node of the span tree is in this tree too
		bintree_amb_ = bintree_amb_ || sp.bintree_amb_;
	}
	const auto& [at, trees] = cached->second;
	if (at == from) return trees;
	// an equal span at another position gives the same tree, moved
	std::unordered_map<tref, tref> moved;
	std::vector<std::pair<tref, bool>> st;
	trefs out;
	for (tref root : trees) {
		st.assign(1, { root, false });
		while (!st.empty()) {
			const auto [x, open] = st.back();
			if (moved.contains(x)) { st.pop_back(); continue; }
			const auto& b = tree::get(x);
			if (!open) {
				st.back().second = true;
				for (tref c : b.children())
					if (!moved.contains(c)) st.push_back({ c, false });
				continue;
			}
			st.pop_back();
			trefs ch;
			for (tref c : b.children()) ch.push_back(moved.at(c));
			// a pnode keeps the hash of its span, so it is made anew
			const pnode v(b.value.first, { b.value.second[0] - at + from,
				b.value.second[1] - at + from });
			moved.emplace(x, tree::get(v, ch));
		}
		out.push_back(moved.at(root));
	}
	return out;
}

template <typename C, typename T>
bool parser<C, T>::span_direct_ok(size_t root) {
	const auto& go = g.opt();
	// an undisambiguated node and a grown rule need the chart
	if (!po.regular_span_direct || o.binarize || !go.auto_disambiguate
		|| !o.dynamic_grow_nts.empty() || po.dynamic_ctx
		|| po.tree_path != parse_tree_path::bintree_path) return false;
	if (direct_changes_ != g.changes() || !(direct_start_ == regular_start_)
		|| direct_longest_ != po.regular_longest_end
		|| direct_nodisambig_ != go.nodisambig_list)
	{
		direct_ok_.clear(), direct_rules_.clear(), direct_list_.clear();
		direct_classes_.clear(), direct_cc_.clear();
		direct_changes_ = g.changes(), direct_start_ = regular_start_;
		direct_longest_ = po.regular_longest_end;
		direct_nodisambig_ = go.nodisambig_list;
	}
	if (root < direct_ok_.size() && direct_ok_[root])
		return direct_ok_[root] == 1;
	auto& ri = g.regular(regular_start_);
	const std::vector<bool>& fixed = g.regular_dfa_rules(regular_start_);
	std::vector<size_t> todo{ root };
	std::set<size_t> met{ root };
	bool ok = true;
	while (ok && !todo.empty()) {
		const size_t nt = todo.back();
		todo.pop_back();
		const std::uint8_t kind = g.nt_kinds(nt);
		if (kind & g.lookahead_kind) {
			ok = !(kind & (g.long_lookahead_kind
				| g.rejected_lookahead_kind));
			continue;
		}
		ok = !go.nodisambig_list.contains(nt) && !(kind & g.eof_kind);
		// a class matches one character and has no rule below it
		if (!ok || (kind & g.cc_kind)) continue;
		// each other child takes its ends from the DFA of its rule
		const auto it = ri.exprs.find(nt);
		ok = kind == 0 && it != ri.exprs.end()
			&& it->second != ri.store.all() && nt < fixed.size()
			&& fixed[nt];
		if (!ok) break;
		if (direct_rules_.size() <= nt) direct_rules_.resize(nt + 1);
		direct_rules_[nt] = { &ri.store.automaton(it->second), nullptr, 0,
			false,
			static_cast<std::uint8_t>(!po.regular_longest_end ? 2
				: ri.longest.contains(nt) ? 1
				: ri.undecided.contains(nt) ? 0 : 2) };
		for (size_t p : g.prod_ids_of_literal(g.nt(nt))) {
			if (!ok) break;
			const lits<C, T>& c = g[p][0];
			// a conjunction or a negation needs the chart
			ok = g.n_conjs(p) == 1 && !c.neg && c.la == lookahead::none;
			for (const lit<C, T>& l : c)
				if (l.nt() && met.insert(l.n()).second)
					todo.push_back(l.n());
		}
	}
	// a class node takes its children from the source productions of the
	// class, so a listed rule below a class needs the item engine too
	std::set<size_t> classes;
	if (ok) {
		std::vector<size_t> below;
		for (size_t nt : met)
			if (g.uses_derived_recipe(nt))
				classes.insert(nt), below.push_back(nt);
		while (ok && !below.empty()) {
			const size_t x = below.back();
			below.pop_back();
			for (size_t p : g.enabled_source_prods(x))
				for (const lits<C, T>& cj : g[p])
					for (const lit<C, T>& l : cj) {
						if (!l.nt()) continue;
						if (go.nodisambig_list.contains(l.n())) ok = false;
						else if (g.uses_derived_recipe(l.n())
							&& classes.insert(l.n()).second)
								below.push_back(l.n());
					}
		}
	}
	// a unit or null cycle needs the visiting set of the item engine path
	if (ok) {
		auto empty = [&](const lit<C, T>& l) {
			return (l.nt() && (g.nt_kinds(l.n()) & g.lookahead_kind))
				|| g.nullable(l);
		};
		std::map<size_t, std::vector<size_t>> next;
		for (size_t nt : met) {
			if (g.nt_kinds(nt)) continue;
			for (size_t p : g.prod_ids_of_literal(g.nt(nt))) {
				const lits<C, T>& c = g[p][0];
				for (size_t i = 0; i != c.size(); ++i) {
					if (!c[i].nt() || (g.nt_kinds(c[i].n())
						& g.lookahead_kind)) continue;
					bool rest = true;
					for (size_t j = 0; j != c.size() && rest; ++j)
						rest = j == i || empty(c[j]);
					if (rest) next[nt].push_back(c[i].n());
				}
			}
		}
		// the node of one character of a class has the first positive
		// literal of a source production as its child, over the same span
		for (size_t x : classes)
			for (size_t p : g.enabled_source_prods(x))
				for (const lits<C, T>& cj : g[p]) {
					if (cj.neg) continue;
					if (!cj.empty() && cj[0].nt())
						next[x].push_back(cj[0].n());
					break;
				}
		std::set<size_t> nodes(met);
		nodes.insert(classes.begin(), classes.end());
		// 0 not seen, 1 on the walk, 2 done
		std::map<size_t, std::uint8_t> seen;
		for (size_t s : nodes) {
			if (!ok || seen[s]) continue;
			std::vector<std::pair<size_t, size_t>> walk{ { s, 0 } };
			seen[s] = 1;
			while (ok && !walk.empty()) {
				const size_t x = walk.back().first;
				const std::vector<size_t>& ys = next[x];
				if (walk.back().second == ys.size()) {
					seen[x] = 2;
					walk.pop_back();
					continue;
				}
				const size_t y = ys[walk.back().second++];
				if (seen[y] == 1) ok = false;
				else if (!seen[y]) seen[y] = 1, walk.push_back({ y, 0 });
			}
		}
	}
	if (ok) for (size_t nt : classes) {
		detail::grow_by_copy(direct_classes_, nt + 1);
		// a field by field write, because a move of child allocates
		direct_class& dc = direct_classes_[nt];
		dc.derived = true, dc.sources = g.enabled_source_prods(nt);
		dc.child.clear();
	}
	// an item of one end at each start makes the walk of a list unique
	auto one_end = [&](const lit<C, T>& l) {
		if (!l.nt()) return !l.is_null();
		const std::uint8_t k = g.nt_kinds(l.n());
		if (k & g.lookahead_kind) return false;
		if (k & g.cc_kind) return true;
		regular_scan_entry& r = direct_rules_[l.n()];
		if (!r.longest)
			r.longest = g.regular_longest(regular_start_, l.n()) ? 1 : 2;
		return r.longest == 1 && !g.nullable(l);
	};
	if (ok) for (size_t nt : met) {
		if (g.nt_kinds(nt) || !is_ebnf_helper(pnode(g.nt(nt), { 0, 0 })))
			continue;
		const auto& ps = g.prod_ids_of_literal(g.nt(nt));
		if (ps.size() != 2) continue;
		direct_list d;
		d.base = d.rec = SIZE_MAX;
		for (size_t p : ps) {
			const lits<C, T>& c = g[p][0];
			if (c.size() == 2 && c[0].nt() && c[0].n() == nt) d.rec = p;
			else if (c.size() == 1) d.base = p;
		}
		if (d.base == SIZE_MAX || d.rec == SIZE_MAX) continue;
		const lit<C, T>& elem = g[d.rec][0][1];
		const lit<C, T>& base = g[d.base][0][0];
		d.null_base = !base.nt() && base.is_null();
		if ((!d.null_base && !(base == elem)) || !one_end(elem)) continue;
		d.on = true;
		if (direct_list_.size() <= nt) direct_list_.resize(nt + 1);
		direct_list_[nt] = d;
	}
	if (direct_ok_.size() <= root) direct_ok_.resize(root + 1, 0);
	direct_ok_[root] = ok ? 1 : 2;
	return ok;
}

template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse_span_tree(std::vector<T> span,
	size_t start, std::optional<T> before, std::optional<T> after,
	parse_options popts)
{
	typename bintree<pnode>::use_check in_store;
	po = popts;
	span_build_ = popts.regular_span_direct ? span_build::fallback
		: span_build::parsed;
	span_emitted_ = false;
	// the direct build reads its tables before _parse can replace them
	if (indexes_corrupt_) reset_indexes(), indexes_corrupt_ = false;
	unwind_mark mark{ *this };
	if (!span_direct_ok(start))
		return parse_span(std::move(span), start, before, after, popts);
	report_.clear();
	po.start = start;
	in_ = std::make_unique<input>(span);
	in_->before = before, in_->after = after;
	while (in_->tnext()) {}
	const lit<C, T> start_lit = g.nt(start);
	// a rule that the build makes one leaf stays a scanned leaf
	regular_scan_init(start_lit);
	lr0_.reset();
	// a lookahead reads the terminal before it from the input
	pos_ = SIZE_MAX;
	look_failed_ = false;
	direct_ = true, direct_failed_ = false, direct_steps_ = 0;
	direct_budget_ = direct_steps_per_char * (span.size() + 1)
		+ direct_steps_min;
	direct_walks_.clear(), direct_pool_.clear();
	const tref fr = build_bintree(start_lit, po);
	direct_ = false;
	if (direct_failed_ || span_failed_ || look_failed_ || !fr)
		return parse_span(std::move(span), start, before, after, popts);
	span_build_ = span_build::direct;
	if (!popts.regular_span_direct_check) {
		result r(*this, std::move(in_), fr, true, error{});
		po = o.parse_opts;
		return r;
	}
	const trefs direct = span_result_;
	const size_t to = span_offset_ + span.size();
	auto r = parse_span(std::move(span), start, before, after, popts);
	// the store interns the nodes, so an equal tree has the same tref
	if (r.found && !r.has_error() && span_result_ != direct)
		r.report().error(idni::diagnostics::code::internal_error,
			messages::regular_span_direct_differs,
			{{ label::name, to_std_string(g.nts.get(start)) },
			 { label::from, span_offset_ }, { label::to, to }});
	return r;
}

template <typename C, typename T>
void parser<C, T>::direct_child_ends(const lit<C, T>& l, size_t s,
	size_t b, bool last, std::vector<size_t>& ends)
{
	auto put = [&](size_t e) { if (!last || e == b) ends.push_back(e); };
	if (!l.nt()) {
		if (l.is_null()) put(s);
		else if (s < b && in_->tat(s) == l.t()) put(s + 1);
		return;
	}
	const size_t nt = l.n();
	const std::uint8_t kind = g.nt_kinds(nt);
	if (kind & g.lookahead_kind) {
		const bool avail = in_->tavail(s);
		const T ch = avail ? in_->tat(s) : in_->after ? *in_->after : T();
		if (look_holds(nt, s, ch, !avail && !in_->after)) put(s);
		return;
	}
	// the scan of the item engine takes a class by the same production
	if (kind & g.cc_kind) {
		if (s < b && direct_class_matches(l, in_->tat(s))) put(s + 1);
		return;
	}
	if (nt >= direct_rules_.size() || !direct_rules_[nt].d) {
		direct_failed_ = true;
		return;
	}
	regular_scan_entry& r = direct_rules_[nt];
	bool universal = false;
	direct_scan_.clear();
	size_t span = 0;
	bool ended = false;
	direct_steps_ += regular_ends(r, s, direct_scan_, universal, span,
		ended);
	if (universal || direct_steps_ > direct_budget_) {
		direct_failed_ = true;
		return;
	}
	std::erase_if(direct_scan_, [&](size_t k) { return s + k > b; });
	keep_longest_end(nt, r, direct_scan_);
	for (size_t k : direct_scan_) put(s + k);
}

// The class sets of the grammar are maps, so a direct build keeps the test
// of each ASCII character.
template <typename C, typename T>
bool parser<C, T>::direct_class_matches(const lit<C, T>& l, T ch) {
	const size_t nt = l.n();
	// a negative char converts to a large value, so it takes the class sets
	std::uint64_t u = 128;
	if constexpr (std::is_integral_v<T>) u = static_cast<std::uint64_t>(ch);
	if (u >= 128) return g.get_char_class_production(l, ch)
		!= static_cast<size_t>(-1);
	if (direct_cc_.size() <= nt) direct_cc_.resize(nt + 1, {});
	std::uint8_t& known = direct_cc_[nt][static_cast<size_t>(u)];
	if (!known) known = g.get_char_class_production(l, ch)
		!= static_cast<size_t>(-1) ? 1 : 2;
	return known == 1;
}

template <typename C, typename T>
bool parser<C, T>::direct_split(const lits<C, T>& c, size_t a, size_t b,
	std::vector<pnode>& pack)
{
	auto& st = direct_choices_;
	auto& ends = direct_ends_;
	st.clear(), ends.clear();
	const size_t k = c.size();
	auto open = [&](size_t i, size_t from) {
		const size_t first = ends.size();
		direct_child_ends(c[i], from, b, i + 1 == k, ends);
		st.push_back({ first, ends.size() - first, 0 });
	};
	// the ends of each child from the shortest give the lowest tuple first
	open(0, a);
	while (!st.empty() && !direct_failed_) {
		direct_choice& top = st.back();
		if (top.next == top.count) {
			ends.resize(top.first);
			st.pop_back();
			continue;
		}
		const size_t e = ends[top.first + top.next++];
		if (st.size() == k) {
			size_t from = a;
			for (size_t i = 0; i != k; ++i) {
				const size_t to = ends[st[i].first + st[i].next - 1];
				pack.push_back(pnode(c[i], { from, to }));
				from = to;
			}
			return true;
		}
		if (++direct_steps_ > direct_budget_) {
			direct_failed_ = true;
			break;
		}
		open(st.size(), e);
	}
	return false;
}

template <typename C, typename T>
void parser<C, T>::direct_packs(const pnode& n, std::vector<pnode>& out) {
	if (direct_failed_) return;
	const size_t nt = n.first.n(), a = n.second[0], b = n.second[1];
	const std::uint8_t kind = g.nt_kinds(nt);
	// a lookahead matches with zero width and has no children
	if (kind & g.lookahead_kind) return;
	// span_direct_ok keeps each class below the root, so a node of one
	// character needs no search of the class sets of the grammar
	if (b == a + 1 && nt < direct_classes_.size()
		&& direct_classes_[nt].derived)
	{
		direct_pool_insert pool{ out };
		derived_class_packs(nt, a, true, pool);
		return;
	}
	if (kind & g.cc_kind) {
		if (b == a + 1)
			out.push_back(pnode(lit<C, T>{ in_->tat(a) }, { a, b }));
		else direct_failed_ = true;
		return;
	}
	if (nt < direct_list_.size() && direct_list_[nt].on) {
		const direct_list& d = direct_list_[nt];
		const lit<C, T>& elem = g[d.rec][0][1];
		auto [it, fresh] = direct_walks_.try_emplace(
			std::uint64_t(nt) << 32 | a);
		std::vector<size_t>& ends = it->second.ends;
		// the nested helper nodes of the list read one walk
		if (fresh) {
			ends.push_back(a);
			const size_t last = in_->tpos();
			for (size_t at = a; !direct_failed_; ) {
				direct_items_.clear();
				direct_child_ends(elem, at, last, false, direct_items_);
				if (direct_items_.size() != 1 || direct_items_[0] == at)
					break;
				at = direct_items_[0];
				ends.push_back(at);
				if (++direct_steps_ > direct_budget_) direct_failed_ = true;
			}
		}
		if (direct_failed_) return;
		size_t& i = it->second.last;
		if (i && ends[i - 1] == b) --i;
		else if (i >= ends.size() || ends[i] != b) {
			const auto e = std::lower_bound(ends.begin(), ends.end(), b);
			if (e == ends.end() || *e != b) {
				direct_failed_ = true;
				return;
			}
			i = static_cast<size_t>(e - ends.begin());
		}
		const bool base = d.null_base ? i == 0 : i == 1;
		const bool rec = i >= (d.null_base ? size_t{1} : size_t{2});
		if (!base && !rec) {
			direct_failed_ = true;
			return;
		}
		const size_t p = base && rec ? std::min(d.base, d.rec)
			: base ? d.base : d.rec;
		if (p == d.base)
			out.push_back(pnode(g[p][0][0],
				{ a, d.null_base ? a : ends[1] }));
		else {
			out.push_back(pnode(g[p][0][0], { a, ends[i - 1] }));
			out.push_back(pnode(g[p][0][1], { ends[i - 1], b }));
		}
		return;
	}
	for (size_t p : g.prod_ids_of_literal(n.first)) {
		if (direct_split(g[p][0], a, b, out)) return;
		if (direct_failed_) break;
	}
	direct_failed_ = true;
}

template <typename C, typename T>
void parser<C, T>::predict(const item& i, container_t& t, T ch,
	bool at_end)
{
	MC(count(cnt.predict_calls);)
	DBGP(std::cout << "    predicting\n";)
	lit<C, T> parl = get_lit(i);
	DBG(assert(parl.nt()));
	DBG(assert(!completed(i)));
	if (!regular_scan_.empty() && regular_predict(i, t)) return;
	// i's own annotation, if any, is looked up once here rather than
	// once per predicted item. A predicted item shares i's span
	// (j.set == i.set), so nothing has advanced past a child yet. Fire
	// stays in scan() and complete(). This only forwards the entries so
	// a group nonterminal predicted here can still reach the child.
	// Copy out first: dyn_child_span is a flat hashmap, so the
	// operator[] insert below can reallocate its backing storage and
	// invalidate ann.
	std::vector<dyn_child_entry> inherited;
	bool has_inherited = false;
	if (!o.dynamic_grow_nts.empty() && !dyn_child_span.empty()) {
		auto ann = dyn_child_span.find(i);
		if (ann != dyn_child_span.end() && std::any_of(
			ann->second.begin(), ann->second.end(),
			[](const auto& e) { return !e.fired; }))
		{
			inherited = ann->second;
			has_inherited = true;
		}
	}
	const auto& prods = g.prod_ids_of_literal(parl);
	if (!prods.empty()) cache_insert(parl.n(), i.set, i);
	bool predicted = false;
	auto predict_one = [&](size_t p, size_t c) {
		item j(i.set, p, c, i.set, 0);
		MC(count(cnt.predict_inserts);)
		if (add(t, j).second) {
			DBGP(print(std::cout <<" +  adding to t \t\t\t",
				j) << "\n";)
		}
		if (has_inherited) merge_dyn_child_span(j, inherited);
		predicted = true;
	};
	// The index holds no position and no end of the input. A grow hook
	// can change the productions during the parse.
	if (po.first_sets && po.predict_index && !at_end
		&& g.first_char_index(ch) < 256
		&& o.dynamic_grow_nts.empty())
	{
		for (const predict_entry& e : predict_candidates(parl.n(), ch))
			if (!e.check || first_can_match(e.prod, e.con, i.set, ch,
				at_end)) predict_one(e.prod, e.con);
	} else for (size_t p : prods)
		for (size_t c = 0; c != g.n_conjs(p); ++c) {
			// A rejected prefix cannot complete this conjunct.
			if (!first_can_match(p, c, i.set, ch, at_end)) {
				MC(count(cnt.predict_lookahead_skips);)
				continue;
			}
			predict_one(p, c);
		}
	// no item of the rule to count, so no count falls to zero
	if (po.enable_gc && !predicted)
		dead_rules.push_back({ parl.n(), i.set });
}
template <typename C, typename T>
void parser<C, T>::scan(const item& i, size_t n, T ch, bool at_end) {
	MC(count(cnt.scan_calls);)
	DBGP(std::cout << "    scanning character: '"<<to_std_string(ch)<<"' ";)
	item j(n + (at_end ? 0 : 1),
		i.prod, i.con, i.from, i.dot + 1);
	// a null literal holds the value 0, so it must not match a NUL byte:
	// it matches only the end of the input, with no width
	const bool ok = get_lit(i).is_null() ? at_end
		: !at_end && ch == get_lit(i).t();
	DBGP(std::cout << (ok ? "SUCCESS" : "FAIL") << "\n";)
	if (!ok) {
		if (po.enable_gc) gcready.insert(i), gc_uncount(i);
		return;
	}
	// a terminal literal carries no head of its own to register against,
	// so j only ever inherits i's entries, matching children registered
	// further back in this same parent's production
	if (!o.dynamic_grow_nts.empty()) {
		auto ann = dyn_child_span.find(i);
		if (ann != dyn_child_span.end()) {
			// copy out first: dyn_child_span is a flat hashmap, so
			// the operator[] insert below can reallocate its backing
			// storage and invalidate ann
			std::vector<dyn_child_entry> entries = ann->second;
			// grow: j is the parent making progress past a child's
			// span, the moment j's position leaves it strictly
			// behind. See complete() for the precondition.
			for (auto& e : entries) {
				if (e.fired || !(e.to < j.set)) continue;
				e.fired = true;
				MC(count(cnt.dynamic_grow_calls);)
				fire_dynamic_grow(get_nt(i).n(), e.child_nt,
					e.from, e.to);
			}
			merge_dyn_child_span(j, entries);
		}
	}
	// the terminal is scanned and new item j comes next, so the previous
	// item i can be marked for gc.
	if (po.enable_gc) gcready.insert(i);
	ensure_chart_rows(j.set + 1);
	DBGP(print(std::cout << " +  adding from scan into S[" << j.set <<
		"]: \t", j) << std::endl;)
	// a completed conjunct waits for its group, and its count keeps its
	// rule alive past the end of this position
	const bool parked = any_conj && completed(j)
		&& g.conjunctive(j.prod) && (gc_count(j), divert(j));
	if (!parked && S[j.set].find(j) == S[j.set].end()) {
		S[j.set].insert(j);
		gc_count(j);
		chart_reach_ = std::max(chart_reach_, size_t{ j.set });
	}
	gc_uncount(i);
	if (need_fromS) {
		MC(count(cnt.fromS_writes);)
		fromS[j.from].insert(j.set);
	}
	DBGP(print(std::cout << "Add Edge: ", i) << " --> ";)
	DBGP(print(std::cout, j) << std::endl;)
}
template <typename C, typename T>
void parser<C, T>::scan_cc_function(const item& i, size_t n, T ch,
	bool at_end, container_t& c)
{
	MC(count(cnt.scan_cc_calls);)
	DBGP(std::cout << "    scanning cc function for char: `"
		<< to_std_string(ch) << "`[" << (int_t) ch << "]" << std::endl;)
	size_t p = 0; // character's prod rule
	DBG(assert(!completed(i)));
	lit<C, T> l = get_lit(i);
	bool eof = at_end;
	//DBG(std::cout << "\tEOF: " << (eof ? "true" : "false") << "\n";)
	bool eof_fn = g.is_eof_fn(l.n());
	auto dead = [&] { if (po.enable_gc) gcready.insert(i), gc_uncount(i); };
	// eof and a lookahead complete without consuming a character
	bool zero_width = eof_fn || g.is_lookahead_fn(l.n());
	if (!eof_fn && zero_width) {
		if (!look_holds(l.n(), n, ch, eof)) return dead();
		p = g.lookahead_production(l.n());
	} else if (eof_fn) {
		if (!eof) return dead();
		auto eofprods = g.prod_ids_of_literal(l);
		p = eofprods.size() == 1 ? *eofprods.begin()
			: g.add_char_class_production(l, ch);
	} else {
		// only the eof class matches at the end of the input
		if (eof) return dead();
		p = g.get_char_class_production(l, ch);
		if (p == static_cast<size_t>(-1)) return dead();
	}
	if (!zero_width) n++;
	if( l.nt()) cache_insert(l.n(), i.set, i);
	item k(n, p, 0, n - (zero_width ? 0 : 1), 1); // complete char functions's char
	DBGP(print(std::cout << " +  adding from cc scan into S[" << k.set <<
		"] \t", k) << "\n";)
	ensure_chart_rows(k.set + 1);
	S[k.set].insert(k);
	chart_reach_ = std::max(chart_reach_, size_t{ k.set });
	if (need_fromS) {
		MC(count(cnt.fromS_writes);)
		fromS[k.from].insert(k.set);
	}
	DBGP(print(std::cout << "Add Edge: ", i) << " --> ";)
	DBGP(print(std::cout, k) << "\n";)
	// i is collectible only after k completes it, in complete()
	if (zero_width) c.insert(k); // complete in this set
}

template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse(const C* data, size_t size,
	parse_options popts)
{
	po = popts;
	return parse(data, size);
}
template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse_span(std::vector<T> span,
	size_t start, std::optional<T> before, std::optional<T> after,
	parse_options popts)
{
	typename bintree<pnode>::use_check in_store;
	report_.clear();
	po = popts;
	po.start = start;
	in_ = std::make_unique<input>(std::move(span));
	in_->before = before, in_->after = after;
	return _parse();
}
template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse(const C* data, size_t size) {
	report_.clear();
	in_ = std::make_unique<input>(data, size,
		po.max_length, o.codec.decode, po.eof);
	return _parse();
}
template <typename C, typename T>
typename parser<C, T>::regular_match_result parser<C, T>::regular_match(
	input& in, size_t nt, size_t start, regular_stop stop,
	const lit<C, T>& from)
{
	// the same rules as regular_scan_init, but a start rule can match too
	if (!g.opt().regular_scan || !o.dynamic_grow_nts.empty()
		|| g.nt_kinds(nt) || g.opt().regular_except.contains(nt))
		return {};
	return regular_walk(in, nt, start, stop, from);
}
template <typename C, typename T>
typename parser<C, T>::regular_match_result parser<C, T>::regular_walk(
	input& in, size_t nt, size_t start, regular_stop stop,
	const lit<C, T>& from) const
{
	regular_match_result m;
	auto& ri = g.regular(from);
	const auto it = ri.exprs.find(nt);
	if (it == ri.exprs.end()) return m;
	const std::vector<bool>& fixed = g.regular_dfa_rules(from);
	if (nt >= fixed.size() || !fixed[nt]) return m;
	m.scanned = true;
	const std::optional<T> prev = start
		? std::optional<T>(in.tat(start - 1)) : in.before;
	auto next = [&](size_t k) -> std::optional<T> {
		if (!in.tavail(start + k)) return std::nullopt;
		return in.tat(start + k);
	};
	ri.store.automaton(it->second).ends_from(prev, next, [&](size_t k) {
		if (stop == regular_stop::first_end) {
			m.end = start + k;
			return false;
		}
		if (!in.tavail(start + k)) m.end = start + k;
		return true;
	});
	return m;
}
template <typename C, typename T>
bool parser<C, T>::matches(const C* data, size_t size, parse_options popts) {
	const lit<C, T> start = popts.start != SIZE_MAX ? g.nt(popts.start)
		: g.start_literal();
	// the parse gives these errors, so it decides them
	if (popts.regular_scan && start.nt() && !g.negation_cycles().has_error()
		&& !g.negation_only_report(start).has_error())
	{
		input in(data, size, popts.max_length, o.codec.decode, popts.eof);
		if (in.known_length() < static_cast<size_t>(UINT32_MAX)) {
			const regular_match_result m = regular_match(in, start.n(), 0,
				regular_stop::whole_input, start);
			if (m.scanned) return m.end.has_value();
		}
	}
	popts.recognize_only = true;
	return parse(data, size, popts).found;
}
template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse(std::basic_istream<C>& is,
	parse_options popts)
{
	po = popts;
	return parse(is);
}
template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse(std::basic_istream<C>& is) {
	report_.clear();
	in_ = std::make_unique<input>(is,
		po.max_length, o.codec.decode, po.eof);
	return _parse();
}
template <typename C, typename T>
parser<C, T>::result  parser<C, T>::parse(const std::string& fn,
	parse_options popts)
{
	po = popts;
	return parse(fn);
}
template <typename C, typename T>
parser<C, T>::result  parser<C, T>::parse(const std::string& fn) {
	report_.clear();
	in_ = std::make_unique<input>(fn,
		po.max_length, o.codec.decode, po.eof, &report_);
	return _parse();
}
#ifdef _WIN32
template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse(const std::wstring& fn,
	parse_options popts)
{
	po = popts;
	return parse(fn);
}
template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse(const std::wstring& fn) {
	report_.clear();
	in_ = std::make_unique<input>(fn,
		po.max_length, o.codec.decode, po.eof, &report_);
	return _parse();
}
#else
template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse(int fd, parse_options popts) {
	po = popts;
	return parse(fd);
}
template <typename C, typename T>
parser<C, T>::result parser<C, T>::parse(int fd) {
	report_.clear();
	in_ = std::make_unique<input>(fd,
		po.max_length, o.codec.decode, po.eof);
	return _parse();
}
#endif
template <typename C, typename T>
parser<C, T>::result parser<C, T>::_parse() {
	// One check for the parse, so each store entry inside it costs one load.
	typename bintree<pnode>::use_check in_store;
	// Entry points clear the report first, so an input error survives here.
	// A chart position and span field is 32-bit, so a longer input cannot
	// be represented and is stopped before the first item is built.
	const size_t max_item_pos = static_cast<size_t>(UINT32_MAX) - 1;
	// the grammar keeps its class sets, so a parse counts only new tests
	MC(const size_t kept_class_tests = g.class_tests_;)
	auto failed_result = [&](error err = {}) -> result {
		if (po.tree_path == parse_tree_path::bintree_path)
			return result(*this, std::move(in_), tref(0), false,
				std::move(err));
		return result(*this, std::move(in_), std::unique_ptr<pforest>(),
			false, std::move(err));
	};
	auto item_limit_result = [&]() -> result {
		report_.error(idni::diagnostics::code::out_of_range,
			messages::input_too_long,
			{{ label::limit, max_item_pos }});
		return failed_result();
	};
	if (in_->known_length() > max_item_pos) {
		result r = item_limit_result();
		po = o.parse_opts;
		return r;
	}
	// a negation cycle on the empty string has no single answer at any
	// position, so the grammar gives none
	if (g.negation_cycles().has_error()) {
		report_.append(g.negation_cycles());
		result r = failed_result();
		po = o.parse_opts;
		return r;
	}
	// a production with negations only and no span to check has no answer
	if (const auto& neg = g.negation_only_report(po.start != SIZE_MAX
		? g.nt(po.start) : g.start_literal()); neg.has_error())
	{
		report_.append(neg);
		result r = failed_result();
		po = o.parse_opts;
		return r;
	}
	// An exception can leave a dense index without buckets, so the next
	// parse replaces the indexes first.
	if (indexes_corrupt_) reset_indexes(), indexes_corrupt_ = false;
	look_failed_ = false;
	unwind_mark mark{ *this };
	std::optional<idni::diagnostics::report::scope_guard> parse_scope;
	// The nodes of an input error stay, so a failing file open survives
	// into the report of the parse it failed.
	if (po.measure_scopes)
		parse_scope.emplace(report_.open(label::parse));
	else if (!report_.has_error())
		report_.reset(label::parse);
#ifdef TAU_PARSER_MEASURE_COUNTERS
	cnt = idni::parser_strings::counters{};
	// Snapshot, don't reset: the tree counters accumulate for the whole
	// thread (post-parse shaping and other parsers share them), so
	// bintree_get_hits/misses/geth_calls below are read back as deltas.
	size_t bintree_hits_before   = tree::get_hits();
	size_t bintree_misses_before = tree::get_misses();
	size_t bintree_geth_before   = tree::geth_calls();
#endif
	debug = po.debug;
	if (debug) {
		if (po.quote_input) {
			std::basic_string<C> tmp = in_->get_string();
			std::cout << "parse: `" << to_std_string(tmp) << "`"
				<< "`[" << tmp.size() << "]";
		} else std::cout << "parse:";
		std::cout << " start sym:" << g.get_start()
			<< "(" << g.get_start().nt() << ")" << "\n";
		// the grammar holds characters and dynamic values of other parses
		if (po.quote_input) g.print_internal_grammar(
			std::cout << "grammar: \n", "\t", true) << "\n";
	}
	// the lines of each item show input characters
	if (!po.quote_input) debug = false;
	// In forest_path the forest is built eagerly; in bintree_path
	// the tref (stored in `fr` below) is built instead.
	std::unique_ptr<pforest> f;
	if (po.tree_path == parse_tree_path::forest_path)
		f = std::make_unique<pforest>();
#ifdef TAU_PARSER_MEASURE_COUNTERS
	auto flush_parsing_counters = [&]() {
		for (const auto& r : regular_scan_)
			if (r.d) count(cnt.regular_scan_states, r.d->states());
		count(cnt.regular_class_tests, g.class_tests_ - kept_class_tests);
		flush_counters(report_, cnt);
		flush_head_counters(label::conjunction_attempts_by_head,
			cnt.head_conjunction_attempts);
		flush_head_counters(label::conjunction_failures_by_head,
			cnt.head_conjunction_failures);
		flush_head_counters(label::lr0_items_by_head, cnt.head_lr0_items);
		report_.kb(label::rss_after,
			measures::current_rss_kb());
		report_.kb(label::peak_rss_after,
			measures::peak_rss_kb());
	};
#endif

	// Grammar productions must be in their final shape before run_earley
	// predicts anything, so the confirmed context syncs in here, ahead
	// of the algorithm proper, and commits or rolls back after it. The
	// context itself is resolved regardless of dynamic_grow_nts, so a
	// hook added outside dynamic_grow_nts firing still gets decided.
	dynamic_context<C>* dyn_ctx = po.dynamic_ctx ? po.dynamic_ctx
		: &internal_dynamic_ctx;
	if (!o.dynamic_grow_nts.empty())
		if (auto s = g.sync_dynamic_context(*dyn_ctx); s.has_error())
			report_.append(std::move(s).report());
	// The recognizer with LR(0) states fires no grow hook. An input that it
	// accepts, and in which no child of the hook completes, needs none. So
	// the pairs are laid aside while it reads. A nullable child completes
	// everywhere, and its hook stays.
	struct laid_aside {
		std::set<std::pair<size_t, size_t>>& nts;
		std::set<std::pair<size_t, size_t>> aside = {};
		bool swap() { return nts.swap(aside), true; }
		~laid_aside() { if (!aside.empty()) swap(); }
	} grow{ o.dynamic_grow_nts };
	grow_children_.clear(), grow_child_completes_ = false;
	dyn_child_span.clear();
	if (o.on_dynamic_grow && !o.dynamic_grow_nts.empty()
		&& !po.lr0_check && std::ranges::none_of(o.dynamic_grow_nts,
			[&](const auto& pair) {
				return g.nullable(g.nt(pair.second)); })
		&& grow.swap())
	{
		if (lr0_applies()) for (const auto& [p, c] : grow.aside)
			grow_children_.insert(c);
		else grow.swap();
	}

	lit<C, T> start_lit;
	bool too_long = false;
	// A stream can lack a seek position, so replay keeps its terminals.
	std::vector<T> replay_chars;
	const bool cache_replay = po.first_sets && in_->isstream()
		&& (!o.on_dynamic_grow || o.dynamic_grow_nts.empty());
	// A negated start conjunct holds when its item is missing, so such a
	// start accepts an input that no item reaches.
	const bool stop_dead = po.stop_at_dead && !g.start_has_negation_only(
		po.start != SIZE_MAX ? g.nt(po.start) : g.start_literal());
	bool dead_stop = false;
#ifdef TAU_PARSER_MEASURE_COUNTERS
	// The read position is known after the replay. A stopped parse of an
	// input with no decoder knows its length with no read.
	auto count_positions = [&]() {
		if (!po.measure_counters) return;
		const size_t known = dead_stop && !in_->has_decoder()
			? in_->fixed_length() : 0;
		report_.count(label::input_length, known ? known : in_->tpos());
		report_.count(label::position_count, in_->tpos());
	};
#endif
	auto run_earley = [&]() {
	size_t n = 0, replay_pos = 0;
	chart_reach_ = 0;
	// fromS is only read by GC drain, so GC off skips every write.
	need_fromS = po.enable_gc;
	// The error report and binarization read the incomplete items. A failed
	// run with first sets reports its error from a replay without them.
	pack_chart_ = po.first_sets && !o.binarize
		&& (!o.on_dynamic_grow || o.dynamic_grow_nts.empty());
	S.clear(), packed_.clear(), snapshot_.clear(), fromS.clear(),
		bin_tnt.clear(), live_count.clear(), live_items.clear(),
		dead_rules.clear(),
		cache.clear(), waiting_.clear(),
		gcready.clear(), sorted_citem.clear(),
		rsorted_citem.clear(), complete_memo.clear(),
		dyn_child_span.clear(), groups_.clear(), done_nts_.clear(),
		negation_hits_.clear(),
		parked_next_.clear(), empty_memo_.clear(), scan_spans_.clear();
	clear_open_waiters();
	reset_suffixes();
	empty_memo_pos_ = SIZE_MAX;
	dyn_child_ids.clear();
	// a variant or a grown rule changes the productions between parses
	predictions_by_first.clear();
	rest_fits_.clear();
	cycle_ = {};
	// no callback to grow anything means no annotation work is needed
	// either, so a registered pair alone never calls an empty
	// std::function
	if (o.on_dynamic_grow)
		for (const auto& [p, ch] : o.dynamic_grow_nts)
			dyn_child_ids.insert(ch);
	//pnode::nid().clear();
	tid = 0;
	// A long input grows the chart by copy past this size, so an early
	// parse error does not reserve a chart for the whole input.
	constexpr size_t reserved_rows_max = size_t{1} << 20;
	S.reserve(std::min(in_->fixed_length() + 2, reserved_rows_max));
	ensure_chart_rows(1);
	if (pack_chart_) packed_.reserve(in_->known_length() + 1);
	start_lit = po.start != SIZE_MAX ? g.nt(po.start)
						: g.start_literal();
	regular_scan_init(start_lit);
	container_t t, c;
	if (seed_end_) {
		// the sets before the window give only the waiters of their origins
		replay_pos = seed_end_;
		cache.resize(seed_end_), seeded_.assign(seed_end_, false);
		while (in_->tpos() < seed_end_ && in_->tnext()) {}
		const auto& lr = *lr0_reject_;
		lr.items_of(*lr.kept_at(seed_end_), seed_end_,
			[&t](const item& x) { t.insert(x); });
	} else for (size_t p : g.prod_ids_of_literal(start_lit))
		for (size_t cj = 0; cj != g.n_conjs(p); ++cj)
			add(t, { 0, p, cj, 0, 0 });
	size_t r = 1, cb = 0; // row and cel beginning
	size_t proc = 0;
	T ch = 0;
	size_t cn = SIZE_MAX;
	bool new_pos = true;
	DBGP(print(std::cout << "\ninitial t:\n", t);)
	do {
		if ((new_pos = (cn != in_->pos()))) cn = in_->pos();
		n = error_replay_ ? replay_pos : in_->tpos();
		MC(if (count_replay_ && error_replay_) ++cnt.error_replay_positions;)
		// The error report reads the full chart of the window.
		if (error_replay_ && error_window_ && n == error_window_) {
			window_entered_ = true;
			po.first_sets = po.regular_scan = false;
			regular_scan_.clear(), pack_chart_ = false;
			// The report reads each item of the window, so the GC stops
			// here and its data of the prefix go.
			po.enable_gc = need_fromS = false;
			fromS.clear(), live_items.clear(), live_count.clear(),
				gcready.clear(), dead_rules.clear();
		}
		// a replay past the read position reads the input as a first run
		const bool read_pos = !error_replay_ || n == in_->tpos();
		bool at_end = read_pos && in_->teof();
		ch = !error_replay_ ? in_->tcur() : at_end ? T{}
			: read_pos ? in_->tcur()
			: cache_replay ? static_cast<T>(replay_chars[n]) : in_->tat(n);
		// a span parse sees the terminal after its span
		if (at_end && in_->after) at_end = false, ch = *in_->after;
		if (cache_replay && !at_end && replay_chars.size() == n)
			replay_chars.push_back(ch);
		if (n > max_item_pos) { too_long = true; break; }
		ensure_chart_rows(n + 1);
		if (debug && debug_at.second > 0) debug =
			debug_at.first <= n && n <= debug_at.second;
		DBGP(std::cout << "\n" << TC.RED() << "=================="
			"======================================================"
			"========\nPOS: '" << cn << "' TPOS: " << n << " CH: '"
			<< to_std_string(ch) << "' (" << ((int) ch) << ") "
			<< TC.CLEAR() <<std::endl;)
		if (po.measure_each_pos && new_pos) {
			if (in_->cur() == (C)'\n') (cb = n), r++;
		}

		MC(size_t pos_iters = 0;)
		size_t done = 0, epoch = reprocess_epoch_;
		revisit_.clear();
		// a lookbehind reads the character of the previous position
		pos_prev_ = n && n == pos_ + 1 ? pos_ch_ : in_->prev(n);
		// a free tail or a free head cannot read an invalid terminal
		if constexpr (terminal_traits<T>::has_invalid_value)
			if (n && is_invalid_terminal(pos_prev_))
				negation_hits_.clear(), suffix_floor_ = n;
		pos_ = n, groups_.clear(), done_nts_.clear(), waiting_.clear();
		suffix_max_.clear();
		pos_ch_ = ch, pos_at_end_ = at_end;
		for (const item& x : parked_next_) t.insert(x);
		parked_next_.clear();
		seed_suffixes(n, !at_end, chart_reach_, [&](size_t w) {
			for (size_t q : g.prod_ids_of_literal(g.nt(w)))
				add(t, { n, q, 0, n, 0 });
		});
		do {
			MC(count(cnt.inner_loop_iterations);)
			MC(count(pos_iters);)
			MC(maks(cnt.t_size_peak, t.size());)
			size_t lproc = 0;
			//DBGP(print(std::cout << "t:\n", t);)
			for (const item& x : t) {
				if (any_conj && completed(x) && g.conjunctive(x.prod)
					&& divert(x)) continue;
				if (S[x.set].insert(x).second) {
					gc_count(x), chart_reach_ = std::max(chart_reach_,
						size_t{ x.set });
					if (x.dot == 0 && !g.suffix_tests().empty())
						open_suffix(x);
				}
				if (need_fromS) {
					MC(count(cnt.fromS_writes);)
					fromS[x.from].insert(x.set);
				}
			}
			// A sparse round must not zero the largest bucket array.
			// Erase from the back to avoid moves of the other items.
			if (t.size() < t.bucket_count() / 8) {
				while (!t.empty()) t.erase(t.end() - 1);
			} else t.clear();
			// A round processes new items of S[n] plus revisit_, the completed
			// empty-span items that predictions at n may wait on. GC erase,
			// grammar growth and span merges bump reprocess_epoch_ (full pass).
			auto waiters = [&] {
				return n < cache.size() ? cache[n].size() : 0; };
			const size_t old_waiters = waiters();
			const auto& cur = S[n].values();
			if (reprocess_epoch_ != epoch
				|| done > cur.size())
				epoch = reprocess_epoch_, done = 0,
				revisit_.clear();
			snapshot_.clear();
			for (size_t k : revisit_) snapshot_.push_back(cur[k]);
			for (size_t k = done; k < cur.size(); ++k) {
				snapshot_.push_back(cur[k]);
				if (completed(cur[k]) && cur[k].from == n)
					revisit_.push_back(k);
			}
			done = cur.size();
			MC(if (count_replay_ && error_replay_ && !po.first_sets
				&& regular_scan_.empty())
				cnt.error_replay_items += snapshot_.size();)
			//DBGP(print(std::cout << "\nto process:\n", snapshot_);)
			for (const item& x : snapshot_) {
				DBGP(print(std::cout << "----------------------"
					"-----------------\n... processing ("
					<< lproc++ << " / " << proc++ << ")" <<
					" at S[" << n << "]: \t", x) << "\n";)
				if (completed(x)) complete(x, t);
				else if (get_lit(x).nt()) {
					if (g.is_cc_fn(get_lit(x).n()))
						scan_cc_function(x, n, ch, at_end,
							c);
					else predict(x, t, ch, at_end);
				} else scan(x, n, ch, at_end);
			}
			//DBGP(print_S(std::cout << "S loop:\n") << "\n";)
			//DBGP(print(std::cout << "t loop:\n", t) << "\n";)
			if (t.empty()) {
				for (const auto& x : c) complete(x, t);
				c.clear();
			}
			// An item of this round can wait for an empty rule that
			// completed before it. complete_memo gives each waiter to a
			// completed item one time, so the rounds end.
			if (t.empty() && waiters() != old_waiters)
				for (size_t k : revisit_) {
					const item x = S[n].values()[k];
					complete(x, t);
				}
			// the closure is at its fixpoint, so the next span is decided
			if (t.empty() && any_conj) decide_spans(t);
			} while (!t.empty() && !cycle_.hit);
			MC(maks(cnt.inner_loop_iterations_max, pos_iters);)
			if (cycle_.hit) break;
			// complete() is never again called on an item of set n
			if (!complete_memo.empty()) complete_memo.clear();
			close_waiters(n);
			MC(maks(cnt.s_max_per_pos, S[n].size());)

		if (po.measure_each_pos && new_pos) {
			std::cout << in_->pos() << " \tln: " << r << " col: "
				<< (n - cb + 1) << " :: ";
		}

		if (po.tree_path == parse_tree_path::forest_path
			&& o.incr_gen_forest)
		{
			const auto& cont = S[n];
			for (auto it = cont.begin(); it != cont.end(); ++it)
				pre_process(*it);
			for (auto it = cont.begin(); it != cont.end(); ++it)
				if (completed(*it) /*&& !negative(*it)*/) {
					pnode curroot(get_nt(*it),
						{ it->from, it->set });
					build_forest(*f, curroot);
				}
		}
		// no later step adds an item, so the parse fails and the rest of
		// the input changes nothing
		if (stop_dead && chart_reach_ <= n && parked_next_.empty()
			&& ((error_replay_ && n < in_->tpos()) || !in_->teof()))
		{
			dead_stop = true;
			break;
		}
		// a parse that cannot go on keeps its chart for the error report
		if (po.enable_gc && S.size() > n + 1 && !S[n + 1].empty()) {
			// a completed item completes its waiters only at its own
			// position, so it keeps its rule alive until the end of it
			for (const item& x : S[n]) if (completed(x)) gc_uncount(x);
			gc_free_dead_rules();
			for (auto it = gcready.begin(); it != gcready.end();) {
				auto rm = *it;
				if ((rm.set + po.gc_lag) <= n) {
					// the binarized tree reads a partial rhs of 2+ symbols
					if (o.binarize && !completed(rm) && rm.dot >= 2) {
						it = gcready.erase(it);
						continue;
					}
					if (pack_chart_) {
						// a closed set keeps no incomplete item, so
						// only the waiter goes
						if (!completed(rm) && get_lit(rm).nt())
							cache_erase(get_lit(rm).n(),
								rm.set, rm);
						MC(count(cnt.gc_collected);)
					} else if (auto its = S[rm.set].find(rm);
						its != S[rm.set].end())
					{
						++reprocess_epoch_;
						S[rm.set].erase(its);
						if (!completed(rm) && get_lit(rm).nt())
							cache_erase(get_lit(rm).n(),
								rm.set, rm);

						// also clean from fromS
						if (auto fit = fromS.find(rm.from);
							fit != fromS.end() ) {
								fit->second.erase(rm.set);
								if (fit->second.empty())
									fromS.erase(fit);
						}

						MC(count(cnt.gc_collected);)
					}
					it = gcready.erase(it);
				}
				else it++;
			}
		}
		if (pack_chart_) pack_set(n);
		//DBGP(print_S(std::cout << "\n") << "\n";)

	} while (error_replay_ ? replay_pos++ < in_->tpos()
		|| (in_->tnext() && (replay_pos = in_->tpos(), true))
		: in_->tnext());
	// a replay can stop before the read position, and the error report
	// reads each row up to it
	ensure_chart_rows(in_->tpos() + 1);
	};

	// gives the old body to each suffix test while it lives
	struct suffix_sources {
		grammar<C, T>& gr;
		const bool on;
		suffix_sources(grammar<C, T>& to, bool want)
			: gr(to), on(want && !to.suffix_tests().empty())
		{
			if (on) gr.use_suffix_sources(true);
		}
		~suffix_sources() { if (on) gr.use_suffix_sources(false); }
	};
	// An accept of the recognizer gives the result and the tree. A reject
	// replays the item engine for the error report.
	std::optional<bool> lr0_found;
	// a failed allocation of an earlier replay leaves no seed and no window
	lr0_.reset(), lr0_reject_.reset(), seed_end_ = 0;
	error_window_ = 0;
	error_replay_ = count_replay_ = use_live_first_ = false;
	if (lr0_applies()) {
		auto _ = report_.open_if(po.measure_scopes, label::lr0_recognizer);
		lr0_found = lr0_recognize();
	}
	if (!grow.aside.empty() && (!lr0_found.value_or(false)
		|| grow_child_completes_))
	{
		if (lr0_found.value_or(false)) in_->rewind();
		lr0_found.reset(), lr0_.reset(), lr0_reject_.reset(), cycle_ = {};
		grow.swap();
	}
	// an exact probe starts where the old body starts no P, so a grow hook
	// gets the calls of the old body only from the old body
	const suffix_sources hooked{ g,
		o.on_dynamic_grow && !o.dynamic_grow_nts.empty() };
	const bool lr0_only = lr0_found && !po.lr0_check;
	// the first run of the item engine gives the error of a cycle, and the
	// error of a parse without a replay
	const bool lr0_skip = lr0_only && (*lr0_found
		|| ((po.first_sets || !regular_scan_.empty()) && !cycle_.hit));
	if (lr0_skip) {
		start_lit = po.start != SIZE_MAX ? g.nt(po.start)
			: g.start_literal();
		// the replay reads the input up to the end that the item engine
		// reaches, and a replay that stops reads the input itself
		if (!*lr0_found && !stop_dead) while (in_->tnext()) {}
		MC(if (po.measure_counters) flush_parsing_counters();)
	} else {
		auto _ = report_.open_if(po.measure_scopes, label::parsing);
		#ifdef TAU_PARSER_MEASURE_COUNTERS
		if (po.measure_counters) {
			report_.kb(label::rss_before,
				measures::current_rss_kb());
			report_.kb(label::peak_rss_before,
				measures::peak_rss_kb());
		}
		#endif
		run_earley();
		MC(if (po.measure_counters) flush_parsing_counters();)
	}

	// these two returns run no replay
	MC(if (too_long || cycle_.hit) count_positions();)
	if (too_long) {
		result r = item_limit_result();
		po = o.parse_opts;
		return r;
	}
	if (cycle_.hit) {
		report_.error(idni::diagnostics::code::runtime_error,
			messages::negation_cycle_span,
			{{ label::name, cycle_.names }, { label::from, cycle_.from },
				{ label::to, cycle_.to }});
		in_->clear();
		error err;
		err.loc = cycle_.to;
		locate(err);
		g.rollback_dynamic();
		if (po.on_recognition_end) po.on_recognition_end(*this);
		release_recognition();
		parse_scope.reset();
		release_chart();
		result r = failed_result(std::move(err));
		po = o.parse_opts;
		return r;
	}

	in_->clear();
	MC({
		size_t s_remaining = 0;
		for (size_t i = 0; i < S.size(); i++) s_remaining += S[i].size()
			+ (i < packed_.size() ? packed_[i].size() : 0);
		count(cnt.s_total_remaining, s_remaining);
		count(cnt.gcready_size_final, gcready.size());
		count(cnt.gc_live_size_final, live_items.size());
	})

	if (debug) debug = false;

	// a start item that completes at the stop position does not span
	// the input
	bool fnd = lr0_skip ? *lr0_found : !dead_stop && found(po.start);
	// the chart holds a guess for each lookahead with no valid check
	if (look_failed_) fnd = false, lr0_found.reset();
	if (lr0_found && !lr0_only && *lr0_found != fnd)
		report_.error(idni::diagnostics::code::internal_error,
			messages::lr0_accept_differs,
			{{ label::expected, std::string(fnd ? "accept" : "reject") },
			 { label::actual, std::string(*lr0_found ? "accept"
				: "reject") }});
	// The error text reads the terminals after the error as a full run has
	// them: the end of the input and a UTF-8 character of up to 4 bytes.
	constexpr size_t error_read_ahead = 4;
	auto get_stopped_error = [&] {
		if (dead_stop) {
			for (size_t k = 0; k != error_read_ahead && in_->tnext(); ++k) {}
			ensure_chart_rows(in_->tpos() + 1);
		}
		return get_error();
	};
	error err;
	if (!fnd && !po.recognize_only && po.find_error && !look_failed_) {
		// The choice of the error set reads the items of the conjuncts,
		// and the GC drops them.
		const bool gc_hides = po.enable_gc && any_neg;
		// the chart of a suffix test holds no item of the free head R
		const bool suffix_hides = !g.suffix_tests().empty();
		if ((po.first_sets || !regular_scan_.empty() || gc_hides
			|| suffix_hides)
			&& (!o.on_dynamic_grow || o.dynamic_grow_nts.empty()))
		{
			// the replay and its report read the old body of each test
			const suffix_sources replay_bodies{ g, !hooked.on };
			// First sets and a failed DFA scan can hide a longer
			// partial prefix. The sets before the window give no item
			// of the report, so the replay builds them in the fast mode.
			const auto saved = po;
			po.measure_counters = po.measure_scopes
				= po.measure_each_pos = false;
			// The GC frees no completed item, so in a negation grammar
			// its own data cost more than it frees in the prefix.
			if (gc_hides) po.enable_gc = false;
			MC(count_replay_ = saved.measure_counters;)
			error_replay_ = true;
			// The GC frees only items that cannot advance, so it keeps
			// the reach and the scan spans of the first run, and the
			// window entry turns it off.
			error_window_ = error_window_of(
				lr0_skip ? lr0_reach_ : chart_reach_);
			window_entered_ = window_missed_ = false;
			// A reject keeps the full sets of its window and the waiters
			// of its live origins, so the replay starts at the window.
			if (error_window_ && lr0_skip && lr0_reject_
				&& lr0_reject_->kept_at(error_window_))
				seed_end_ = error_window_;
			// a replay from 0 reads no recognizer
			else lr0_reject_.reset();
			// A conjunct that cannot complete its rule still has live
			// items, and the window and the lines read them.
			if (error_window_ && any_conj && po.first_sets) {
				if (live_first_changes_ != g.changes())
					live_first_sets_ = g.make_first_sets(
						grammar<C, T>::first_join::any),
					live_first_changes_ = g.changes();
				use_live_first_ = true;
			}
			if (error_window_) run_earley();
			use_live_first_ = false;
			// The recognizer can reach further than the item engine, so a
			// window can hold no item. The sets before it hold no
			// incomplete item.
			if (!window_entered_ || window_missed_
				|| last_set() == SIZE_MAX || negation_tail()
				|| negation_before_window()) {
				error_window_ = seed_end_ = 0;
				seeded_.clear(), lr0_reject_.reset();
				po.regular_scan = po.first_sets = false;
				po.enable_gc = saved.enable_gc && !any_neg;
				run_earley();
			}
			err = get_stopped_error();
			error_window_ = seed_end_ = 0;
			error_replay_ = count_replay_ = false;
			seeded_.clear(), lr0_reject_.reset();
			po = saved;
			MC(if (po.measure_counters) {
				report_.count(label::error_replay_items,
					cnt.error_replay_items);
				report_.count(label::error_replay_positions,
					cnt.error_replay_positions);
			})
		} else err = get_stopped_error();
	}
	MC(count_positions();)
	// progress past a child is strong evidence, not proof the parent
	// completes, so a confirmed grow only survives a successful parse;
	// this runs regardless of dynamic_grow_nts, so a hook added outside
	// its firing is decided too, by the end of the very next parse
	if (fnd) g.commit_dynamic(*dyn_ctx);
	else g.rollback_dynamic();

	// The tree builders read S, the sorted indexes and the binarization
	// temporaries; every other recognition container is dead here.
	if (po.on_recognition_end) po.on_recognition_end(*this);
	release_recognition();

	tref fr = 0;
	if (po.recognize_only) {
		// A span parse of the build fails only when the DFA and the item
		// engine of a regular rule disagree, so a debug build checks it.
		DBG(if (fnd && po.tree_path == parse_tree_path::bintree_path) {
			const auto saved = po;
			po.recognize_only = po.debug = po.measure
				= po.measure_each_pos = po.measure_forest
				= po.measure_preprocess = po.measure_scopes
				= po.measure_counters = false;
			build_bintree(start_lit, po);
			MC(bintree_hits_before = tree::get_hits();
				bintree_misses_before = tree::get_misses();
				bintree_geth_before = tree::geth_calls();)
			po = saved;
			assert(!span_failed_);
		})
		f.reset();
	} else if (po.tree_path == parse_tree_path::bintree_path) {
		// bintree is always built post-parse; incr_gen_forest is ignored.
		fr = build_bintree(start_lit, po);
		if (span_failed_) fr = nullptr, fnd = false, err = {};
	} else {
		if (!o.incr_gen_forest) init_forest(*f, start_lit, po);
		else f->root(pnode(start_lit, { 0, in_->tpos() }));
	}
	if (look_failed_) fr = nullptr, f.reset();
	// Read after build_bintree/init_forest, where tree::get() interning
	// actually happens; deltas cover only this parse. bintree_nodes stays
	// process-wide, the tree counters count for each thread.
	MC(if (po.measure_counters) {
		cnt.bintree_get_hits   = tree::get_hits()   - bintree_hits_before;
		cnt.bintree_get_misses = tree::get_misses() - bintree_misses_before;
		cnt.bintree_geth_calls = tree::geth_calls() - bintree_geth_before;
		cnt.bintree_nodes      = tree::node_count();
		if (cnt.bintree_get_hits)
			report_.count(label::bintree_get_hits,
				cnt.bintree_get_hits);
		if (cnt.bintree_get_misses)
			report_.count(label::bintree_get_misses,
				cnt.bintree_get_misses);
		if (cnt.bintree_geth_calls)
			report_.count(label::bintree_geth_calls,
				cnt.bintree_geth_calls);
		if (cnt.bintree_nodes)
			report_.count(label::bintree_nodes,
				cnt.bintree_nodes);
		// the span parses run in the build, after the counters above
		if (cnt.regular_span_parses) {
			report_.count(label::regular_span_parses,
				cnt.regular_span_parses);
			report_.count(label::regular_span_us, cnt.regular_span_us);
		}
		if (cnt.regular_span_failures)
			report_.count(label::regular_span_failures,
				cnt.regular_span_failures);
		if (cnt.regular_span_direct)
			report_.count(label::regular_span_direct,
				cnt.regular_span_direct);
		if (cnt.regular_span_direct_fallbacks)
			report_.count(label::regular_span_direct_fallbacks,
				cnt.regular_span_direct_fallbacks);
		if (cnt.regular_span_emitted)
			report_.count(label::regular_span_emitted,
				cnt.regular_span_emitted);
	})

	if (f) {
		DBGP(
		MC({
			auto usen = f->count_useful_nodes(f->root());
			auto usenc = usen.first + usen.second;
			const size_t total = cnt.s_total_remaining
				+ cnt.gc_collected;
			std::cout << "\nGC: Useful nodes"
				<< usen.first << "+" << usen.second
				<< "=" << usenc << "\n";
			if (total)
				std::cout << "\nGC: useful% = "
					<< 100*usenc / total << std::endl;
			if (total > usenc)
				std::cout << "\nGC: achieved% = "
					<< 100*cnt.gc_collected
						/ (total - usenc) << std::endl;
			if (total)
				std::cout << "\nGC: potential% = "
					<< 100*(total - usenc) / total
					<< std::endl;
		})
		)
	}

	parse_scope.reset();
	release_chart();
	if (po.tree_path == parse_tree_path::bintree_path) {
		result r(*this, std::move(in_), fr, fnd, std::move(err));
		po = o.parse_opts;
		return r;
	}
	result r(*this, std::move(in_), std::move(f), fnd, std::move(err));
	po = o.parse_opts;
	return r;
}
// Recognition is over and the result is decided. Every container the tree
// builders do not read is freed here, before the tree build, so it does not
// fragment the heap under the tree allocations.
template <typename C, typename T>
void parser<C, T>::release_recognition() {
	auto drop = [](auto& c) { detail::drop_container(c); };
	drop(snapshot_), drop(revisit_), drop(fromS),
	drop(cache), drop(open_nt_), drop(open_nts_), drop(waiting_),
	drop(live_count),
	drop(live_items), drop(dead_rules),
	drop(gcready), drop(complete_memo), drop(dyn_child_span), drop(groups_),
	drop(done_nts_), drop(suffix_max_), drop(negation_hits_), drop(possible_nt_),
	drop(possible_list_),
	drop(possible_conj_), drop(parked_next_);
}
// The tree and the error report are built. The chart and the binarization
// temporaries the tree builders read go back to the allocator instead of
// staying in the parser until the next parse.
template <typename C, typename T>
void parser<C, T>::release_chart() {
	auto drop = [](auto& c) { detail::drop_container(c); };
	drop(S), drop(packed_), drop(bin_tnt), drop(sorted_citem),
	drop(rsorted_citem), drop(seeded_);
	lr0_.reset(), lr0_reject_.reset();
}
template <typename C, typename T>
void parser<C, T>::pack_set(size_t n) {
	if (packed_.size() <= n) packed_.resize(n + 1);
	auto& v = packed_[n];
	v.reserve(static_cast<size_t>(std::count_if(S[n].begin(), S[n].end(),
		[this](const item& x) { return completed(x); })));
	for (const item& x : S[n]) if (completed(x)) v.push_back(x);
	auto key = [this](const item& x) {
		return std::tuple<size_t, size_t, size_t, size_t>(
			head_of(x), x.from, x.prod, x.con);
	};
	std::sort(v.begin(), v.end(), [&key](const item& a, const item& b) {
		return key(a) < key(b);
	});
	// In place: a swap of a dense set allocates in noexcept.
	S[n].clear(), S[n].rehash(0);
}
template <typename C, typename T>
std::span<const typename parser<C, T>::item> parser<C, T>::packed_items(
	size_t set, size_t nt, size_t from_lo, size_t from_hi) const
{
	if (set >= packed_.size()) return {};
	const auto& v = packed_[set];
	auto lo = std::partition_point(v.begin(), v.end(),
		[&](const item& x) {
			const size_t h = head_of(x);
			return h < nt || (h == nt && x.from < from_lo);
		});
	auto hi = std::partition_point(lo, v.end(), [&](const item& x) {
		return head_of(x) == nt && x.from <= from_hi;
	});
	return { lo, hi };
}
template <typename C, typename T>
std::vector<typename parser<C, T>::item> parser<C, T>::chart_set(size_t n)
	const
{
	const auto items = chart_items(n);
	return { items.begin(), items.end() };
}
template <typename C, typename T>
std::span<const typename parser<C, T>::item> parser<C, T>::chart_items(
	size_t n) const
{
	if (pack_chart_ && n < packed_.size()) return packed_[n];
	if (n < S.size()) return S[n].values();
	return {};
}
template <typename C, typename T>
bool parser<C, T>::found(size_t start) {
	//DBGP(print(std::cout << "Slast:\n", S[in_->tpos()]) << std::endl;)
	bool f = false;
	const size_t tp = in_->tpos();
	auto has = [&](const item& x) {
		if (!pack_chart_) return S[tp].find(x) != S[tp].end();
		auto r = packed_items(tp, head_of(x), 0, 0);
		return std::find(r.begin(), r.end(), x) != r.end();
	};
	for (size_t n : g.prod_ids_of_literal(start != SIZE_MAX ? g.nt(start)
							: g.start_literal()))
	{
		// divert() keeps a matched negated conjunct out of the chart, so
		// only the group shows that it failed the whole input
		if (g.conjunctive(n) && pos_ == tp)
			if (auto it = groups_.find({ n, 0 }); it != groups_.end()
				&& it->second.value == conj_value::no) continue;
		f = true;
		item probe(in_->tpos(), n, 0, 0, 0);
		for (size_t c = 0; c != g.n_conjs(n); ++c) {
			probe = item(in_->tpos(), n, c, 0, g.len(n, c));
			bool neg = g[n][c].neg;
			//DBG(print(std::cout << "search: ", probe) << "\n";)
			//DBG(std::cout << "neg: " << neg << "\n";)
			// a positive prefix test ends on a prefix, no item spans it all
			if (!neg && g.negation_prefix(n, c))
				f = negation_hits_.contains(hit_key(n, c, 0));
			else if (const auto* st = g.suffix_of(n, c); st && pos_ == tp)
				f = suffix_value(*st, 0) == conj_value::yes;
			else f = has(probe) != neg;
			if (!f)	break;
		}
		if (f) break;
	}
	return f;
}

/*
template <typename C, typename T>
std::vector<typename parser<C, T>::item> parser<C, T>::sorted_citem(
	std::pair<size_t, size_t> ntpos)
{
	std::vector<item> items;
	if (memo.find(ntpos) != memo.end()) return memo[ntpos];
	for (size_t set : fromS[ntpos.second]) for (auto& i : S[set])
		if (completed(i)) {
			if (i.from == ntpos.second &&
				g(i.prod).n()==ntpos.first) items.push_back(i);
		}
		else if (o.binarize && i.dot >= 2 && i.from == ntpos.second) {
			std::vector<lit<C, T>> v(g[i.prod][i.con].begin(),
				g[i.prod][i.con].begin() + i.dot);
			lit<C, T> l;
			if (bin_tnt.find(v) == bin_tnt.end()) {
				l = g.runtime_nt(get_fresh_tnt());
				bin_tnt.insert({ v, l });
			}
			else l = bin_tnt[v];
			if (l.n() == ntpos.first) items.push_back(i);
		}
	return memo.insert({ ntpos, items }), items;
}
template <typename C, typename T>
std::vector<typename parser<C, T>::item> parser<C, T>::rsorted_citem(
	std::pair<size_t, size_t> ntpos)
{
	std::vector<item> items;
	if (rmemo.find(ntpos) != rmemo.end()) return rmemo[ntpos];
	for (auto& i : S[ntpos.second])
		if (completed(i)) {
				if (g(i.prod).n() == ntpos.first)
					items.push_back(i);
		}
		else if (o.binarize && i.dot >=2) {
			std::vector<lit<C, T>> v(g[i.prod][i.con].begin(),
				g[i.prod][i.con].begin() + i.dot);
			lit<C, T> l;
			if (bin_tnt.find(v) == bin_tnt.end()) {
				l = g.runtime_nt(get_fresh_tnt());
				bin_tnt.insert({ v, l });
			}
			else l = bin_tnt[v];
			if (l.n() == ntpos.first) items.push_back(i);
		}
	return rmemo.insert({ ntpos, items }), items;
}
*/
//------------------------------------------------------------------------------
template <typename C, typename T>
bool parser<C, T>::error::at_eof() const {
	return unexp.size() != 0 && end;
}
//------------------------------------------------------------------------------
template <typename C, typename T>
std::string parser<C, T>::error::to_str(info_lvl elvl, size_t line_start) const{
	if (ctxt.size() == 0) return "";
	// A partial text must not become the report of a syntax error.
	string_out ss;
	bool eof = at_eof();
	if (!quoted) {
		ss << "Syntax Error";
		if (invalid_input) ss << ": Unexpected invalid UTF-8";
		else if (eof) ss << ": Unexpected end of file";
		ss << " at " << (line_start+line) << ":" << col
			<< " (" << loc+1 << ")";
		return ss.str();
	}
	if (!eof && !invalid_input) {
		if constexpr (sizeof(T) == 1 && !std::is_same_v<T, bool>)
			ss << unexp_display;
		else for (const auto& t : unexp) {
			std::string s = t.to_std_string();
			if (s.size() >= 2) ss << s.substr(1, s.size() - 2);
		}
	}
	std::string s{ ss.str() }; ss.str("");
	ss << "Syntax Error";
	if (invalid_input) ss << ": Unexpected invalid UTF-8";
	else if (eof || s.empty()) ss << ": Unexpected end of file";
	else {
		char quote = unexp.size() > 1 ? '"' : '\'';
		ss << ": Unexpected " << quote << s << quote;
	}
	ss << " at " << (line_start+line) << ":" << col << " (" << loc+1 << ")";
	ss << ": ";
	// Byte error text is valid UTF-8 so callers can decode it as UTF-8.
	if constexpr (sizeof(T) == 1 && !std::is_same_v<T, bool>) {
		std::string ctx;
		ctx.reserve(ctxt.size());
		for (size_t i = ctxt.size(); i-- > 1; )
			ctx.push_back(static_cast<char>(ctxt[i]));
		std::string ctx_out;
		detail::append_error_bytes(ctx_out, ctx, false);
		ss << ctx_out;
	} else for (size_t i = ctxt.size(); i-- > 1; ) {
		const T c = ctxt[i];
		// a NUL and a byte 0xFF are input, so they show as escapes
		if constexpr (std::is_same_v<T, bool>
			|| !std::is_integral_v<T>) ss << c;
		else if (c == static_cast<T>(0)) ss << "\\0";
		// the message already names the input that did not decode
		else if (is_invalid_terminal(c)) continue;
		else if constexpr (sizeof(T) == 1) {
			if (c == static_cast<T>(0xFF)) ss << "\\xff";
			else ss << c;
		} else if constexpr (std::is_same_v<T, char32_t>)
			ss << to_std_string(c);
		else ss << c;
	}
	if (elvl == INFO_BASIC) return ss.str();
	for (auto& e : expv) {
		if (elvl == INFO_DETAILED ? e.same_item : e.same_chain) continue;
		ss << "\n...expecting " << e.exp << " due to (" << e.prod_nt
			<< " =>" << e.prod_body << ")";
		if (elvl == INFO_DETAILED) continue;
		size_t tab = 0;
		const size_t max_bk_nest = 10; // 0 to disable
		for (auto& bk : e.bktrk) {
			tab++;
			if (tab == max_bk_nest) break;
			ss << "\n\t";
			for (size_t i = 0; i < tab; i++) ss << " ";
			ss << "..required from \"" << bk.exp << "\" in (" <<
				bk.prod_nt << " =>" << bk.prod_body << ")";
		}
	}
	return ss.str();
}
template <typename C, typename T>
std::vector<typename parser<C, T>::item> parser<C, T>::back_track(
	const item& obj)
{
	std::vector<item> ret;
	std::set<item> exists;
	item cur = obj;
	while (true) {
	//cerr<< S[cur.from].size() << " " << "(" << cur.from << " " << cur.set <<") ";
	//cerr<< get_nt(cur)<< " "<< g[cur.prod][cur.con] << endl
		const lit<C, T> head = get_nt(cur);
		auto waits = [&](const item& a) {
			return !completed(a) && exists.find(a) == exists.end()
				&& get_lit(a) == head && cur.from == a.set;
		};
		// A packed set keeps its waiters only in the waiter index. The
		// smallest origin decides, so no mode reads the order of a set.
		if (cur.from < seed_end_) seed_waiters(cur.from);
		if (cur.from >= cache.size() || !head.nt()) break;
		const auto& v = cache[cur.from];
		const auto [lo, hi] = waiters_of(v, head.n());
		const item* next = nullptr;
		for (size_t k = lo; k != hi; ++k)
			if (!dead(v[k]) && waits(v[k].it)
				&& (!next || origin_first(v[k].it, *next)))
				next = &v[k].it;
		if (!next) break;
		cur = *next, exists.insert(cur);
		ret.push_back(cur);
	}
	return ret;
}
template <typename C, typename T>
void parser<C, T>::predict_all_at(size_t n) {
	// Re-create exactly the items predict() skipped at set `n`: every
	// conjunct whose first literal could not match the character
	// there. Nothing below such a conjunct was reachable, so no
	// deeper prediction is needed, and a skipped conjunct starts with
	// a terminal or a character class, so no nullable advance either.
	if (n >= S.size()) return;
	bool at_end = n >= in_->tpos();
	T ch = at_end ? static_cast<T>(0) : in_->tat(n);
	if (at_end && in_->after) at_end = false, ch = *in_->after;
	std::vector<item> snapshot(S[n].begin(), S[n].end());
	for (const item& x : snapshot) {
		if (completed(x) || !get_lit(x).nt()
			|| g.is_cc_fn(get_lit(x).n())) continue;
		for (size_t p : g.prod_ids_of_literal(get_lit(x)))
			for (size_t c = 0; c != g.n_conjs(p); ++c)
				if (!first_can_match(p, c, n, ch, at_end))
					S[n].insert(item(n, p, c, n, 0));
	}
}
// A lookaround shows its form, so a report names no helper.
template <typename C, typename T>
std::string parser<C, T>::lit_text(const lit<C, T>& l) const {
	if (l.nt() && g.is_lookahead_fn(l.n())) return g.lookaround_form(l.n());
	if (l.nt() && g.is_icase_literal(l.n())) return g.icase_form(l.n());
	string_out ss;
	ss << l;
	return ss.str();
}
template <typename C, typename T>
std::string parser<C, T>::lit_words(const lit<C, T>& l) const {
	if (l.nt() && g.is_lookahead_fn(l.n())) return g.lookaround_words(l.n());
	return lit_text(l);
}
template <typename C, typename T>
std::set<size_t> parser<C, T>::positive_rules() const {
	std::set<size_t> seen;
	const lit<C, T> start = po.start != SIZE_MAX ? g.nt(po.start)
		: g.start_literal();
	if (!start.nt()) return seen;
	std::vector<size_t> todo{ start.n() };
	seen.insert(start.n());
	while (!todo.empty()) {
		const size_t n = todo.back();
		todo.pop_back();
		for (size_t p : g.prod_ids_of_literal(g.nt(n))) {
			// a rule of negated conjuncts only has no positive part
			bool positive = false;
			for (const lits<C, T>& cj : g[p]) positive = positive || !cj.neg;
			for (const lits<C, T>& cj : g[p]) if (!cj.neg || !positive)
				for (const lit<C, T>& l : cj)
					if (l.nt() && seen.insert(l.n()).second)
						todo.push_back(l.n());
		}
	}
	return seen;
}
template <typename C, typename T>
typename parser<C, T>::positive_support parser<C, T>::support_facts() const {
	positive_support s;
	s.rules = positive_rules();
	const lit<C, T> start = po.start != SIZE_MAX ? g.nt(po.start)
		: g.start_literal();
	if (start.nt()) s.start = start.n();
	std::set<size_t> neg;
	std::vector<size_t> todo;
	auto add = [&](size_t n) { if (neg.insert(n).second) todo.push_back(n); };
	for (size_t p = 0; p < g.size(); ++p)
		for (const lits<C, T>& cj : g[p]) if (cj.neg)
			for (const lit<C, T>& l : cj) if (l.nt()) add(l.n());
	while (!todo.empty()) {
		const size_t n = todo.back();
		todo.pop_back();
		for (size_t p : g.prod_ids_of_literal(g.nt(n)))
			for (const lits<C, T>& cj : g[p])
				for (const lit<C, T>& l : cj) if (l.nt()) add(l.n());
	}
	for (size_t n : neg) if (s.rules.contains(n)) s.shared.insert(n);
	return s;
}
// A rule that only positive conjuncts reach needs no chain: each parent of
// its items is positive.
template <typename C, typename T>
bool parser<C, T>::supported(const item& x, positive_support& s) {
	if (negative(x)) return false;
	const size_t r = get_nt(x).n();
	if (!s.rules.contains(r)) return false;
	if (!s.shared.contains(r) || (r == s.start && x.from == 0)) return true;
	return supported_waits(x.from, s).contains(r);
}
// The sets of the parents come first, so a long chain needs no deep stack.
// A set before the window holds no full chart, so it supports nothing, and
// a negation tail then runs the full replay.
template <typename C, typename T>
const std::set<size_t>& parser<C, T>::supported_waits(size_t k,
	positive_support& s)
{
	if (auto it = s.waits.find(k); it != s.waits.end()) return it->second;
	auto waits_shared = [&](const item& y) {
		if (completed(y)) return false;
		const lit<C, T> l = get_lit(y);
		return l.nt() && s.shared.contains(l.n());
	};
	auto chained = [&](const item& y) {
		const size_t r = get_nt(y).n();
		return !negative(y) && s.shared.contains(r)
			&& !(r == s.start && y.from == 0);
	};
	std::vector<size_t> todo{ k };
	while (!todo.empty()) {
		const size_t j = todo.back();
		if (s.waits.contains(j)) { todo.pop_back(); continue; }
		bool ready = true;
		if (j >= error_window_) for (const item& y : S[j])
			if (y.from < j && waits_shared(y) && chained(y)
				&& !s.waits.contains(y.from))
				todo.push_back(y.from), ready = false;
		if (!ready) continue;
		todo.pop_back();
		std::set<size_t> w;
		if (j >= error_window_) {
			for (const item& y : S[j])
				if (waits_shared(y) && (chained(y) ? y.from < j
					&& s.waits.at(y.from).contains(get_nt(y).n())
					: !negative(y) && s.rules.contains(get_nt(y).n())))
					w.insert(get_lit(y).n());
			// a prediction of this set takes the support of its rule
			for (bool more = true; more; ) {
				more = false;
				for (const item& y : S[j])
					if (y.from == j && waits_shared(y) && chained(y)
						&& w.contains(get_nt(y).n())
						&& w.insert(get_lit(y).n()).second)
						more = true;
			}
		}
		s.waits.emplace(j, std::move(w));
	}
	return s.waits.at(k);
}
template <typename C, typename T>
bool parser<C, T>::positive_reach(size_t j, positive_support& s) {
	auto positive = [&](const item& x) { return supported(x, s); };
	for (const item& x : S[j]) if (positive(x)) return true;
	if (j == 0 || j <= error_window_) return false;
	// a scan that ends a conjunct leaves the end to its group, not to S[j]
	const T ch = in_->tat(j - 1);
	for (const item& y : S[j - 1]) {
		if (!positive(y) || completed(y) || !g.conjunctive(y.prod)
			|| size_t(y.dot) + 1 != n_literals(y)) continue;
		const lit<C, T>& l = get_lit(y);
		if (!l.nt() && !l.is_null() && l.t() == ch) return true;
	}
	return false;
}
template <typename C, typename T>
size_t parser<C, T>::last_set() {
	for (size_t i = in_->tpos() + 1; i-- > 0; ) if (S[i].size()) return i;
	return SIZE_MAX;
}
// A set that only a negated conjunct reaches gives no error position: the
// positive conjunct died at an earlier set.
template <typename C, typename T>
size_t parser<C, T>::error_set() {
	const size_t last = any_conj ? last_set() : SIZE_MAX;
	if (last == SIZE_MAX) return in_->tpos();
	positive_support s = support_facts();
	for (size_t j = last + 1; j-- > 0; )
		if (positive_reach(j, s)) return j;
	return in_->tpos();
}
template <typename C, typename T>
bool parser<C, T>::negation_item(const item& t) const {
	return !g.conjunctive(t.prod) && completed(t)
		&& get_nt(t).to_std_string().rfind("__N_", 0) == 0;
}
// divert() keeps the end of a conjunct out of the chart, but the chart holds
// the item before its last literal and the end of that literal.
template <typename C, typename T>
bool parser<C, T>::conjunct_ended(size_t p, size_t c, size_t f, size_t i) {
	const lits<C, T>& cj = g[p][c];
	const size_t n = cj.size();
	if (!n) return f == i;
	auto waits_at = [&](size_t k) {
		return S[k].find(item(k, p, c, f, n - 1)) != S[k].end();
	};
	const lit<C, T>& l = cj[n - 1];
	if (!l.nt()) return l.is_null() ? i == in_->tpos() && waits_at(i)
		: i > f && l.t() == in_->tat(i - 1) && waits_at(i - 1);
	for (const item& x : S[i])
		if (completed(x) && x.from >= f && get_nt(x).n() == l.n()
			&& ((n == 1 && x.from == f) || waits_at(x.from)))
			return true;
	return false;
}
// The report reads the sets of a negated span, and the sets before the
// window hold no incomplete item. negation_only() also reads the sets where
// a negated rule starts.
template <typename C, typename T>
bool parser<C, T>::negation_before_window() {
	const size_t last = error_window_ ? last_set() : SIZE_MAX;
	if (last == SIZE_MAX) return false;
	bool any_negation = false;
	for (const item& x : S[last])
		if (negation_item(x)) {
			if (x.from < error_window_) return true;
			any_negation = true;
		}
	// negation_only() runs only for a last set with a negation item
	if (!any_negation) return false;
	std::optional<std::set<size_t>> negated;
	for (const item& x : S[last]) {
		if (x.from >= error_window_) continue;
		if (!negated) {
			negated.emplace();
			for (size_t p = 0; p < g.size(); ++p)
				for (const lits<C, T>& cj : g[p])
					if (cj.neg && cj.size() == 1 && cj[0].nt())
						reach_rules(cj[0].n(), *negated);
		}
		if (negated->contains(get_nt(x).n())) return true;
	}
	return false;
}
template <typename C, typename T>
void parser<C, T>::reach_rules(size_t h, std::set<size_t>& seen) {
	std::vector<size_t> todo;
	if (seen.insert(h).second) todo.push_back(h);
	while (!todo.empty()) {
		const size_t n = todo.back();
		todo.pop_back();
		for (size_t p : g.prod_ids_of_literal(g.nt(n)))
			for (const lits<C, T>& cj : g[p])
				for (const lit<C, T>& l : cj)
					if (l.nt() && seen.insert(l.n()).second)
						todo.push_back(l.n());
	}
}
template <typename C, typename T>
bool parser<C, T>::starts_parse(size_t r, size_t k) const {
	const lit<C, T> start = po.start != SIZE_MAX ? g.nt(po.start)
		: g.start_literal();
	return k == 0 && start.nt() && start.n() == r;
}
// A failed copy of a negated rule can start before the span that the
// negation rejects, and its items read no text for a positive reading.
template <typename C, typename T>
bool parser<C, T>::negation_only(const item& x) {
	auto negated = [this](const item& y) {
		const lits<C, T>& cj = g[y.prod][y.con];
		return cj.neg && cj.la == lookahead::none;
	};
	if (negated(x)) return true;
	// a rule and the set where it starts
	using start = std::pair<size_t, size_t>;
	std::set<start> seen{ { get_nt(x).n(), x.from } };
	std::vector<start> todo{ { get_nt(x).n(), x.from } };
	while (!todo.empty()) {
		const auto [r, o] = todo.back();
		todo.pop_back();
		// a use of the start rule in itself hides that the parse needs it
		if (starts_parse(r, o)) return false;
		bool predicted = false;
		auto go_up = [&](const item& y) {
			predicted = true;
			if (negated(y)) return;
			const start up{ get_nt(y).n(), y.from };
			if (seen.insert(up).second) todo.push_back(up);
		};
		// a packed set keeps its waiters only in the waiter index
		if (o < error_window_) {
			if (o >= cache.size()) return false;
			const auto& v = cache[o];
			const auto [lo, hi] = waiters_of(v, r);
			for (size_t k = lo; k != hi; ++k)
				if (!dead(v[k])) go_up(v[k].it);
		} else for (const item& y : S[o])
			if (!completed(y) && get_lit(y).nt() && get_lit(y).n() == r)
				go_up(y);
		if (!predicted) return false;
	}
	return true;
}
template <typename C, typename T>
bool parser<C, T>::negation_tail() {
	const size_t last = any_conj ? last_set() : SIZE_MAX;
	if (last == SIZE_MAX) return false;
	positive_support s = support_facts();
	return !positive_reach(last, s);
}
template <typename C, typename T>
typename parser<C, T>::error parser<C, T>::get_error() {
	DBG(assert(!pack_chart_);)
	error err;
	auto& in = *in_;
	if (error_texts_changes_ != g.changes())
		lit_texts_.clear(), nt_texts_.clear(),
		error_texts_changes_ = g.changes();
	auto text_of = [this](const lit<C, T>& l) -> const std::string& {
		auto it = lit_texts_.find(l);
		if (it == lit_texts_.end())
			it = lit_texts_.emplace(l, lit_text(l)).first;
		return it->second;
	};
	auto nt_text_of = [this](const lit<C, T>& l) -> const std::string& {
		auto it = nt_texts_.find(l);
		if (it == nt_texts_.end()) {
			string_out es;
			es << l;
			it = nt_texts_.emplace(l, es.str()).first;
		}
		return it->second;
	};
	// A byte literal of the grammar can hold any byte, as the input can.
	auto field = [](std::string s) {
		if constexpr (sizeof(T) == 1 && !std::is_same_v<T, bool>) {
			std::string out;
			detail::append_error_bytes(out, s, false);
			return out;
		} else return s;
	};
	// An item comes back in many lines and back tracks, and a conjunct in
	// many items, so each gets its text one time.
	std::unordered_map<item, typename error::exp_prod_t, item_hash> ept_of;
	std::map<std::pair<size_t, size_t>, std::vector<const std::string*>>
		conj_texts;
	std::map<size_t, const std::string*> nt_texts;
	auto item2_ept = [&](const item& t) -> const typename error::exp_prod_t& {
		auto [hit, fresh] = ept_of.try_emplace(t);
		if (!fresh) return hit->second;
		const lits<C, T>& cj = g[t.prod][t.con];
		auto [ct, new_conj] = conj_texts.try_emplace({ t.prod, t.con });
		if (new_conj) {
			ct->second.reserve(cj.size());
			for (const lit<C, T>& l : cj) ct->second.push_back(&text_of(l));
		}
		auto [nt, new_nt] = nt_texts.try_emplace(t.prod);
		if (new_nt) nt->second = &nt_text_of(get_nt(t));
		const std::vector<const std::string*>& texts = ct->second;
		typename error::exp_prod_t& ept = hit->second;
		const lit<C, T> l = get_lit(t);
		// lit_words() gives lit_text() for each literal but a lookaround
		const bool own_words = l.nt() && g.is_lookahead_fn(l.n());
		ept.exp = field(t.dot < texts.size() && !own_words ? *texts[t.dot]
			: lit_words(l));
		ept.prod_nt = field(*nt->second);
		std::string body;
		size_t len = 16;
		for (const std::string* s : texts) len += s->size() + 4;
		body.reserve(len);
		if (cj.neg) body += "~( ";
		body += lookaround_op(cj.la);
		for (size_t i = 0; i < texts.size(); i++) {
			body += ' ';
			if (t.dot == i) body += "• ";
			body += *texts[i];
		}
		if (cj.neg) body += " )";
		body += " [", body += std::to_string(t.from), body += ',',
		body += std::to_string(t.set), body += ']';
		ept.prod_body = field(std::move(body));
		return ept;
	};	// find error location and build error stream
	in.clear();
	//DBGP(std::cout << "tpos: " << in.tpos() << "\n";)
	//DBGP(print_S(std::cout << "S:\n") << "\n";)
	for (size_t i = error_set() + 1; i-- > 0; ) if (S[i].size()) {
		//DBG(std::cout << "get_error i pos = " << i << "\n";)
		// predict() skipped every production whose first literal
		// could not match the character here; the report must
		// still list them as expected.
		predict_all_at(i);
		size_t from = 0;
		bool unexp_neg = false;
		auto is_neg = [this](const item& t) { return negation_item(t); };
		// A positive conjunct of p from f that waits at i and did not end
		// at i needs more text, so the negation did not stop the parse.
		auto in_progress = [&](size_t p, size_t f) {
			for (size_t c = 0; c != g.n_conjs(p); ++c) {
				const lits<C, T>& cj = g[p][c];
				if (cj.neg) continue;
				std::set<size_t> rules;
				for (const lit<C, T>& l : cj)
					if (l.nt()) reach_rules(l.n(), rules);
				bool waits = false;
				for (const item& x : S[i]) {
					if (completed(x) || x.from == x.set || x.from < f)
						continue;
					waits = waits || (x.prod == p && x.con == c
						&& x.from == f) || rules.contains(get_nt(x).n());
				}
				if (waits && !conjunct_ended(p, c, f, i)) return true;
			}
			return false;
		};
		// The negation rejects the span only where each positive conjunct
		// of p ends on it.
		auto rejected = [&](size_t p, size_t f) {
			for (size_t c = 0; c != g.n_conjs(p); ++c) {
				const lits<C, T>& cj = g[p][c];
				if (!cj.neg && cj.la == lookahead::none
					&& !conjunct_ended(p, c, f, i)) return false;
			}
			return true;
		};
		// The other items of S[i] then belong to the rejected rule. An item
		// over f, or of another rule, read the text another way (as `a-b-c d`
		// against `bf & ~bf_sub`), so the rejection did not fail.
		auto read_elsewhere = [&](size_t f, const std::set<size_t>& own) {
			for (const item& x : S[i])
				if (!is_neg(x) && x.from != x.set
					&& (!own.contains(get_nt(x).n())
						|| (x.from < f && !negation_only(x))
						// a full parse of the text up to i
						|| (completed(x) && starts_parse(
							get_nt(x).n(), x.from))))
					return true;
			return false;
		};
		// The earliest start decides, so no mode reads the order of the set.
		const item* neg = nullptr;
		for (const item& t : S[i]) {
			if (!is_neg(t)) continue;
			if (neg && (neg->from < t.from
				|| (neg->from == t.from && *neg < t))) continue;
			const size_t n = get_nt(t).n();
			std::set<size_t> own;
			bool open = false, matched = false;
			reach_rules(n, own);
			for (size_t p = 0; p < g.size(); ++p)
				for (const lits<C, T>& cj : g[p])
					if (cj.neg && cj.size() == 1 && cj[0].nt()
						&& cj[0].n() == n)
						reach_rules(g(p).n(), own),
						open = open || in_progress(p, t.from),
						matched = matched || rejected(p, t.from);
			if (!open && matched && !read_elsewhere(t.from, own)) neg = &t;
		}
		if (neg) {
			err.unexp = {};
			for (size_t k = neg->from; k < neg->set; ++k)
				err.unexp.emplace_back(in.tat(k));
			err.loc = neg->from, unexp_neg = true;
		}
		// the item of each line of err.expv, and the items of its chain
		std::vector<item> keys;
		const auto conjs = conj_items(i);
		// The items of a conjunctive rule from one origin give the same
		// lines, so each rule and origin gives them one time.
		std::set<std::pair<size_t, size_t>> conj_done;
		using item_key = std::tuple<uint32_t, uint16_t, uint16_t>;
		auto key_of = [](const item& x) {
			return item_key{ x.prod, x.con, x.dot };
		};
		std::vector<std::vector<item_key>> chains;
		auto add_chain = [&](const std::vector<item>& bv) {
			auto& c = chains.emplace_back();
			c.reserve(bv.size() + 1);
			c.push_back(key_of(keys.back()));
			for (const item& b : bv) c.push_back(key_of(b));
		};
		// smallest length item that may be used as delimiter
		for (const item& t : S[i]) {
			//DBG(print(std::cout << "t0 = ", t) << "\n";)
			if (t.from > from && t.from != t.set)
				from = t.from;
			// the error names the rejected text, not the rule that rejects it
			if (unexp_neg && negation_only(t)) continue;
			//DBG(print(std::cout << "t1 = ", t) << "\n";)
			item x(t);
			if (g.conjunctive(t.prod)) {
				if (!conj_done.emplace(t.prod, t.from).second) continue;
				// the back track reads only the rule and the origin of t
				std::optional<std::vector<typename error::exp_prod_t>>
					bktrk;
				std::vector<item> bv;
				for (size_t c = 0; c != g.n_conjs(t.prod); ++c){
					const auto cj = conjs.find({ t.prod, c, t.from });
					const bool ok = cj != conjs.end();
					const item cit = ok ? cj->second
						: item(0, 0, 0, 0, 0);
					//DBGP(std::cout << "c: " << c << " ok: " << ok;)
					//DBGP(if (ok) print(std::cout<< " cit: ", cit);)
					//DBGP(std::cout << std::endl;)
					if (!ok || !completed(cit)) {
						//DBGP(std::cout << "err 1: " << unexp << std::endl;)
						x = item(x.set, x.prod, c, x.from, cit.dot);
						//DBG(print(std::cout << "x = ", x) << "\n";)
						err.expv.emplace_back(
							item2_ept(x));
						keys.push_back(x);
						if (!bktrk) {
							bv = back_track(t);
							bktrk.emplace();
							for (const item& b : bv)
								bktrk->emplace_back(
									item2_ept(b));
						}
						err.expv.back().bktrk = *bktrk;
						// each line has its own chain, also with a
						// shared back track
						add_chain(bv);
					}
				}
			} else {
				//ignoring empty string, completed and nts
				if (completed(t) || (get_lit(t).nt()
					&& !g.is_cc_fn(get_lit(t).n())) ||
						(!get_lit(t).nt()
					&& get_lit(t).is_null())) {
						//DBG(std::cout << "continue\n";)
						continue;
					}
				//DBG(std::cout << "err2 " << std::endl;)
				err.expv.emplace_back(item2_ept(x));
				keys.push_back(x);
				auto bv = back_track(x);
				for (const item& b : bv) err.expv.back()
						.bktrk.emplace_back(item2_ept(b));
				add_chain(bv);
			}
		}
		// The order of item gives the order of the lines, so no mode
		// reads the order of the set. A stable sort can hide a failed
		// allocation, and equal items give equal lines.
		std::vector<size_t> order(keys.size());
		for (size_t k = 0; k != order.size(); ++k) order[k] = k;
		std::sort(order.begin(), order.end(), [&keys](size_t a, size_t b) {
			return keys[a] < keys[b] || (!(keys[b] < keys[a]) && a < b);
		});
		// A level shows the line of the first origin for the lines that
		// differ from it only in origins: by the item, or by the item and
		// the chain when the level shows the chain.
		std::set<item_key> items_shown;
		std::set<std::vector<item_key>> chains_shown;
		std::vector<typename error::exp_prod_t> sorted;
		sorted.reserve(order.size());
		for (size_t k : order) {
			auto& e = sorted.emplace_back(std::move(err.expv[k]));
			e.same_item = !items_shown.insert(key_of(keys[k])).second;
			e.same_chain = !chains_shown.insert(std::move(chains[k]))
				.second;
		}
		err.expv.swap(sorted);
		if (!unexp_neg)
			err.unexp = lits<C, T>{ { in.tat(i) } },
				err.loc = i;

		break;
	}
	locate(err);
	return err;
}
template <typename C, typename T>
void parser<C, T>::locate(error& err) {
	auto& in = *in_;
	auto near_ctxt = [&in](size_t from, size_t pos) {
		std::vector<T> errctxt;
		// using from as delimiter..
		for (size_t p = pos + 1; p > from; )
			errctxt.push_back(in.tat(--p));
		return errctxt;
	};
	// Generic, so a token input never compiles the cast to a byte.
	auto append_char_bytes = [&in](auto& bytes, size_t from) {
		for (size_t j = from; j < in.tpos() && bytes.size() < 4; ++j)
			bytes.push_back(static_cast<char>(in.tat(j)));
	};
	err.end = err.loc == in.tpos();
	if (err.loc != SIZE_MAX && err.loc == in.invalid_tpos())
		err.invalid_input = true, err.input_pos = in.invalid_pos();
	err.line = 1;
	size_t line_start = 0;
	if (err.loc != SIZE_MAX) {
		const text_position at = position_at(
			[&in](size_t j) { return in.tat(j); }, err.loc);
		err.line = at.line, err.col = at.col, line_start = at.line_start;
	}
	// a non-empty context marks a syntax error for each reader of the error
	if (!po.quote_input) {
		err.quoted = false;
		err.ctxt.assign(1, T{});
		for (auto& t : err.unexp) t = lit<C, T>(T{});
		// a rule of a dynamic value holds input, so no rule is listed
		err.expv.clear();
		return;
	}
	size_t width = 1;
	if constexpr (sizeof(T) == 1 && !std::is_same_v<T, bool>)
		if (err.loc != SIZE_MAX) {
			// the context ends after the whole refused character
			std::string bytes;
			append_char_bytes(bytes, err.loc);
			width = detail::error_char_size(bytes);
		}
	err.ctxt = err.loc != SIZE_MAX ? near_ctxt(line_start, err.loc + width)
		: near_ctxt(0, 0);
	if constexpr (sizeof(T) == 1 && !std::is_same_v<T, bool>) {
		err.unexp_display.clear();
		std::string bytes;
		for (const auto& t : err.unexp)
			bytes.push_back(static_cast<char>(t.t()));
		// one refused byte can be the lead byte of a longer character
		if (bytes.size() == 1 && err.loc != SIZE_MAX) {
			append_char_bytes(bytes, err.loc + 1);
			bytes.resize(detail::error_char_size(bytes));
		}
		detail::append_error_bytes(err.unexp_display, bytes, true);
	}
}
template <typename C, typename T>
int parser<C, T>::do_preprocess() {
#if defined(TAU_PARSER_MEASURE_SCOPES) \
	|| defined(TAU_PARSER_MEASURE_COUNTERS)
	int count = 0;
	auto run = [&]() {
		for (size_t n = 0; n < in_->tpos() + 1; n++)
			for (const item& i : chart_items(n)) {
				if (po.measure_counters) ++count;
				pre_process(i);
			}
	};
	report_.step(po.measure_scopes && po.measure_preprocess,
		label::preprocess, [&] { run(); });
	return count;
#else
	for (size_t n = 0; n < in_->tpos() + 1; n++)
		for (const item& i : chart_items(n)) pre_process(i);
	return 0;
#endif
}

template <typename C, typename T>
void parser<C, T>::pre_process(const item& i) {
	//DBGP(print(std::cout << " *  preprocessing\t\t\t", i) << std::endl;)
	//sorted_citem[G[i.prod][0].n()][i.from].emplace_back(i);
	// citems_to() searches each entry of sorted_citem by set
	auto add_from = [this](size_t nt, const item& i) {
		auto& v = sorted_citem[{ nt, i.from }];
		DBG(assert(v.empty() || v.back().set <= i.set);)
		v.emplace_back(i);
	};
	if (completed(i))
		add_from(g(i.prod).n(), i),
		rsorted_citem[{ g(i.prod).n(), i.set }].emplace_back(i);
	else if (o.binarize) {
		// Precreating temporaries to help in binarisation later
		// each temporary represents a partial rhs production with
		// atleast 3 symbols
		if (i.dot >= 2) {
			std::vector<lit<C, T>> v(g[i.prod][i.con].data(),
					g[i.prod][i.con].data() + i.dot);
			lit<C, T> l;
			if (bin_tnt.find(v) == bin_tnt.end()) {
				l = g.runtime_nt(get_fresh_tnt());
				bin_tnt.insert({ v, l });
			}
			else l = bin_tnt[v];
						//DBG(print(std::cout, i);)
			//cout<< "\n" << d->get(tlit.n()) << v << std::endl;
			add_from(l.n(), i);
			rsorted_citem[{ l.n(), i.set }].emplace_back(i);
		}
	}
}

template <typename C, typename T>
typename parser<C, T>::shaper_tables& parser<C, T>::tables_for(bool shape,
	const shaping_options* s) const
{
	static const shaping_options no_shaping{};
	const shaping_options& opts = shape ? *s : no_shaping;
	if (!shaper_tables_ || !shaper_tables_->fits(g.changes(), shape, opts))
		shaper_tables_ = std::make_unique<shaper_tables>(g.changes(), shape,
			opts);
	return *shaper_tables_;
}

template <typename C, typename T>
parser<C, T>::node_shaper::node_shaper(const parser& p,
	const shaping_options* s) : p(p), shaping(s),
	shape(s && !s->has_inline_path()), tables(p.tables_for(shape, s)),
	to_inline(tables.to_inline),
	amb_id(p.g.ambiguity_nt().n()), offset(p.span_offset_) {}

template <typename C, typename T>
bool parser<C, T>::node_shaper::check_allowed(const pnode& n) const {
	if (!p.g.opt().auto_disambiguate) return false;
	for (auto& nt : p.g.opt().nodisambig_list)
		if (n.first.nt() && n.first.n() == nt) return false;
	return true;
}

template <typename C, typename T>
bool parser<C, T>::node_shaper::listed(const pnode& n) const {
	return n.first.nt() && p.g.opt().nodisambig_list.count(n.first.n()) > 0;
}

// A compare of the name for each node is slow, so a build compares the name
// of each id one time.
template <typename C, typename T>
bool parser<C, T>::node_shaper::is_ebnf(const pnode& n) {
	if (!n.first.nt()) return false;
	constexpr size_t base = grammar<C, T>::runtime_nt_base;
	const bool runtime = n.first.n() >= base;
	const size_t id = runtime ? n.first.n() - base : n.first.n();
	auto& table = runtime ? tables.ebnf_known_runtime : tables.ebnf_known;
	if (id >= table.size()) table.resize(id + 1, -1);
	if (table[id] < 0) table[id] = p.is_ebnf_helper(n) ? 1 : 0;
	return table[id] == 1;
}

// The trim drops all children of such a node. A listed node keeps its
// alternatives, so only a node that the build disambiguates is a leaf.
template <typename C, typename T>
bool parser<C, T>::node_shaper::childless(const pnode& n) const {
	return shaping && n.first.nt() && check_allowed(n)
		&& shaping->to_trim_children.contains(n.first.n());
}

template <typename C, typename T>
bool parser<C, T>::node_shaper::trims_child(const pnode& parent,
	const pnode& c) const
{
	return shaping && trimmable_child<C, T>(parent, c, *shaping);
}

template <typename C, typename T>
bool parser<C, T>::node_shaper::trims_terminals(const pnode& v) const {
	if (!v.first.nt()) return false;
	const size_t n = v.first.n();
	return (shaping->trim_terminals
			&& !shaping->dont_trim_terminals_of.contains(n))
		|| shaping->to_trim_children_terminals.contains(n);
}

template <typename C, typename T>
void parser<C, T>::node_shaper::without_terminals(trefs& ch) {
	std::erase_if(ch, [](tref c) {
		const auto& t = tree::get(c);
		return !t.is_nt() && !t.is_null();
	});
}

// A node to inline keeps its terminals until its parent takes them.
// An __AMB__ node keeps its children, so it trims their terminals.
template <typename C, typename T>
tref parser<C, T>::node_shaper::drop_terminals(tref c) {
	const auto& t = tree::get(c);
	if (!trims_terminals(t.value)) return c;
	trefs ch;
	for (tref cc : t.children()) ch.push_back(cc);
	const size_t n = ch.size();
	without_terminals(ch);
	return ch.size() == n ? c : tree::get(t.value, ch);
}

// a listed node keeps its alternatives, so it keeps a node of its own
template <typename C, typename T>
bool parser<C, T>::node_shaper::inlines(const pnode& n) {
	return shape && to_inline(n) && !listed(n);
}

template <typename C, typename T>
tref parser<C, T>::node_shaper::node_at(const pnode& v, const tref* ch,
	size_t n) const
{
	return offset ? tree::get(pnode(v.first, { v.second[0] + offset,
		v.second[1] + offset }), ch, n) : tree::get(v, ch, n);
}

// The children come trimmed from the loop that builds the nodes.
template <typename C, typename T>
tref parser<C, T>::node_shaper::make(const pnode& v, const tref* ch,
	size_t n)
{
	if (!shape) return node_at(v, ch, n);
	const bool amb = v.first.nt() && v.first.n() == amb_id;
	made.clear();
	for (size_t i = 0; i != n; ++i) {
		const auto& ct = tree::get(ch[i]);
		if (!to_inline(ct.value)) made.push_back(ch[i]);
		else if (amb) made.push_back(drop_terminals(ch[i]));
		else for (tref cc : ct.children()) made.push_back(cc);
	}
	if (!amb && !to_inline(v) && trims_terminals(v))
		without_terminals(made);
	return node_at(v, made);
}

template <typename C, typename T>
tref parser<C, T>::emit_direct(const pnode& root, node_shaper& sh) {
	if (!root.first.nt()) return sh.leaf_at(root);
	auto& st = emit_stack_;
	auto& kids = emit_kids_;
	st.clear(), kids.clear();
	// one buffer holds the children of all open nodes, so a node makes no
	// vector
	auto open = [&](const pnode& n, size_t from) {
		const bool ebnf = sh.is_ebnf(n);
		if (!ebnf && sh.childless(n)) {
			kids.push_back(sh.leaf_at(n));
			return;
		}
		// a span scans only the rules that the trim makes one leaf, so the
		// item engine takes the span of any other scanned rule
		if (n.first.nt() && regular_leaf(n.first.n())) {
			direct_failed_ = true;
			return;
		}
		const size_t first = direct_pool_.size();
		direct_packs(n, direct_pool_);
		if (direct_failed_) return;
		if (direct_pool_.size() == first) {
			if (!ebnf) kids.push_back(sh.leaf_at(n));
			return;
		}
		const size_t owner = from == SIZE_MAX ? SIZE_MAX
			: st[from].kids_owner;
		const bool inl = !ebnf && owner != SIZE_MAX && sh.inlines(n);
		const size_t self = st.size();
		st.push_back({ n, first, direct_pool_.size() - first, 0,
			ebnf || inl ? owner : self,
			ebnf && from != SIZE_MAX ? st[from].tree_parent
				: ebnf ? SIZE_MAX : self,
			kids.size(), ebnf, inl });
	};
	open(root, SIZE_MAX);
	while (!st.empty() && !direct_failed_) {
		emit_entry& e = st.back();
		if (e.next_child < e.pack_size) {
			const pnode nxt = direct_pool_[e.pack_first + e.next_child++];
			if (e.tree_parent != SIZE_MAX
				&& sh.trims_child(st[e.tree_parent].node, nxt)) continue;
			if (!nxt.first.nt()) kids.push_back(sh.leaf_at(nxt));
			else open(nxt, st.size() - 1);
			continue;
		}
		if (!e.flatten && !e.inl) {
			const tref r = sh.make(e.node, kids.data() + e.kids_first,
				kids.size() - e.kids_first);
			kids.resize(e.kids_first);
			kids.push_back(r);
		}
		direct_pool_drop(e.pack_first);
		st.pop_back();
	}
	if (direct_failed_) return nullptr;
	span_result_ = kids;
	span_emitted_ = true;
	return kids.empty() ? nullptr : kids[0];
}
// build_bintree: preprocesses S items and builds a tref directly from them.
// When auto_disambiguate is on, picks the parse with smallest production id
// and within it the alternative with smallest spans. When off, wraps
// alternatives under __AMB__ nodes.
template <typename C, typename T>
tref parser<C, T>::build_bintree(const lit<C, T>& start_lit,
	[[maybe_unused]] const parse_options& opts)
{
	span_cache_.clear();
	span_result_.clear();
	span_failed_ = false;
	bin_tnt.clear();
	sorted_citem.clear();
	rsorted_citem.clear();
	tid = 0;
	bintree_amb_ = false;
	pnode root(start_lit, { 0, in_->tpos() });

	// The child scan reads S directly. Binarization needs the temporaries
	// that pre_process() adds to the indexes.
	use_citem_index = o.binarize;
	if (use_citem_index) {
		int preprocess_count = do_preprocess();
		if (opts.debug) {
			report_.info(messages::preprocess,
				{{label::size, preprocess_count}});
			report_citem_sizes();
		}
	}

	node_shaper sh(*this, opts.build_shaping);

	std::set<pnode> visiting;

	// collects the child packs of a node; sets ad_allowed for the node
	auto collect_packs = [&](const pnode& node, bool& ad_allowed,
		bool keep_all) -> value_packs
	{
		value_packs packs;
		ad_allowed = !keep_all && sh.check_allowed(node);
		const size_t nt = node.first.n(), from = node.second[0],
			set = node.second[1];
		if (set == from + 1 && g.uses_derived_recipe(nt)) {
			derived_class_packs(nt, from, ad_allowed, packs);
			return packs;
		}
		if (!lr0_ && set >= S.size()) return packs;
		auto matches = [&](const item& cur) {
			return cur.from == from && completed(cur)
				&& g(cur.prod).n() == nt;
		};
		// a binarization temporary is no production head, so its items
		// come from the index that pre_process() fills
		static const std::basic_string<C> bin_prefix = from_str<C>(
			std::string("__B_"));
		std::vector<item> bin_items;
		const bool temp = use_citem_index
			&& g.nt_name(nt).starts_with(bin_prefix);
		if (temp) {
			const auto ends = citems_to(sorted_citem, nt, from, set);
			bin_items.assign(ends.begin(), ends.end());
		}
		const std::span<const item> cands = temp
			? std::span<const item>(bin_items)
			: lr0_ ? lr0_->completed(set, nt, from, from)
			: pack_chart_ ? packed_items(set, nt, from, from)
			: std::span<const item>(S[set].values());
		const auto leads = any_conj ? lead_conjuncts(cands, nt, from, set)
			: std::map<size_t, size_t>{};
		auto matches_cand = [&](const item& cur) {
			return (temp || matches(cur)) && gives_children(leads, cur);
		};

		if (ad_allowed) {
			// the conjunct index decides among the conjuncts of one
			// production, so the chart order does not
			std::pair<size_t, size_t> best{ SIZE_MAX, SIZE_MAX };
			for (auto& cur : cands) {
				if (!matches_cand(cur)) continue;
				const std::pair<size_t, size_t> id{
					g.choice_id(cur.prod), cur.con };
				if (id >= best) continue;
				std::vector<pnode> nxtlits;
				value_packs cur_packs;
				if (o.binarize)
					binarize_comb(cur, cur_packs);
				else
					sbl_chd_forest(cur, nxtlits,
						cur.set, cur_packs);
				if (!cur_packs.empty()) {
					best = id;
					packs = std::move(cur_packs);
				}
			}
		} else {
			for (auto& cur : cands) {
				if (!matches_cand(cur)) continue;
				std::vector<pnode> nxtlits;
				value_packs cur_packs;
				if (o.binarize)
					binarize_comb(cur, cur_packs);
				else
					sbl_chd_forest(cur, nxtlits,
						cur.set, cur_packs);
				for (auto& p : cur_packs)
					packs.insert(std::move(p));
			}
		}
		// A predefined class that a derived class replaced is not in the
		// chart, so its child is the character itself.
		if (packs.empty() && set == from + 1 && g.is_cc_fn(nt)
			&& !g.cc_fns.is_derived(nt) && !g.is_eof_fn(nt)
			&& !g.is_lookahead_fn(nt))
				packs.insert({ pnode(lit<C, T>{ in_->tat(from) },
					{ from, set }) });
		return packs;
	};

	// One frame per node under construction. A flattened EBNF helper
	// delivers its children to the nearest ancestor that builds a node,
	// so a long repetition costs stack frames on the heap, not the C stack.
	struct frame {
		pnode node;
		size_t sink;             // frame index that takes the output
		// the frame whose children list takes the children of this frame
		size_t to;
		bool flatten = false;    // EBNF helper: no node of its own
		// a node to inline: no node of its own, but it stays the tree
		// parent for the trim of its children
		bool inl = false;
		bool amb = false;        // one alternative node per pack
		// EBNF helper: its packs become alternatives of the sink
		bool lift = false;
		// a cycle cut below: the subtree depends on the open frames
		bool cut = false;
		std::vector<std::vector<pnode>> packs;
		size_t pi = 0, ei = 0;
		trefs children, alts;
		// a lifted helper: the children of each of its packs
		std::vector<trefs> lifted{};
		// each lifted helper of this node: its place in children, and
		// the children of each of its packs
		std::vector<std::pair<size_t, std::vector<trefs>>> lifts{};
	};
	std::vector<frame> stack;
	trefs result;
	// Two packs of an ambiguous frame can share a node, so a finished node
	// keeps its tree while such a frame is open.
	std::unordered_map<pnode, tref> built;
	size_t shared = 0;
	auto sink_of = [&](size_t fi) -> trefs& {
		return fi == SIZE_MAX ? result : stack[fi].children;
	};
	auto to_of = [&](size_t fi) {
		return fi == SIZE_MAX ? SIZE_MAX : stack[fi].to;
	};
	// A node to inline under a parent that inlines its children gives its
	// children to that parent at once. A node of its own would copy all
	// children lifted from below again on each level.
	auto inlines = [&](const pnode& n, size_t from, bool flatten) {
		if (flatten || from == SIZE_MAX || !sh.inlines(n)) return false;
		const size_t t = to_of(from);
		return t != SIZE_MAX && !stack[t].amb;
	};
	auto push_frame = [&](const pnode& n, size_t from, bool flatten,
		bool amb_node, std::vector<std::vector<pnode>>&& packs)
	{
		size_t sink = from == SIZE_MAX ? SIZE_MAX
			: stack[from].flatten ? stack[from].sink : from;
		const bool inl = !amb_node && inlines(n, from, flatten);
		visiting.insert(n);
		if (amb_node) ++shared;
		stack.push_back(frame{ n, sink,
			flatten || inl ? to_of(sink) : stack.size(), flatten, inl,
			amb_node, false, false, std::move(packs), 0, 0,
			{}, {}, {}, {} });
	};
	// The frame of the node that takes the children of frame fi in the
	// tree. A helper's children belong to the node of its sink.
	auto tree_parent = [&](size_t fi) {
		while (fi != SIZE_MAX && (stack[fi].flatten || stack[fi].lift))
			fi = stack[fi].sink;
		return fi;
	};
	// a helper has no node of its own, so its sink's directive decides
	auto sink_lifts = [&](size_t si) {
		return si != SIZE_MAX && sh.listed(stack[si].node) && !stack[si].amb;
	};
	auto open_node = [&](const pnode& n, size_t from) {
		bool ebnf = sh.is_ebnf(n);
		size_t si = from == SIZE_MAX ? SIZE_MAX
			: stack[from].flatten ? stack[from].sink : from;
		bool lift = ebnf && sink_lifts(si);
		const size_t to = to_of(from);
		// a scanned match has no items below it: a leaf where the trim
		// drops its children, else the trees of a parse of its span
		if (n.first.nt() && regular_leaf(n.first.n())) {
			if (!ebnf && sh.childless(n)) {
				sink_of(to).push_back(sh.leaf_at(n));
				return;
			}
			// the children of a helper meet the trim of their tree parent
			const size_t pi = from == SIZE_MAX ? SIZE_MAX
				: tree_parent(from);
			for (tref c : span_trees(n))
				if (!(ebnf && pi != SIZE_MAX && sh.trims_child(
					stack[pi].node, tree::get(c).value)))
						sink_of(to).push_back(c);
			return;
		}
		if (!ebnf && sh.childless(n)) {
			sink_of(to).push_back(sh.leaf_at(n));
			return;
		}
		bool ad_allowed = false;
		value_packs packs = collect_packs(n, ad_allowed, lift);
		trefs& out = sink_of(to);
		if (packs.empty()) {
			if (!ebnf) out.push_back(sh.leaf_at(n));
			return;
		}
		if (packs.size() == 1)
			push_frame(n, from, ebnf, false, { *packs.begin() });
		else if (ad_allowed)
			push_frame(n, from, ebnf, false,
				{ pick_best_pack(packs, pack_value_node{}) });
		else {
			// the printed order of the alternatives is their content
			// order, so it does not change with the hash function
			std::vector<std::vector<pnode>> alts(packs.begin(), packs.end());
			std::ranges::sort(alts, [](const auto& x, const auto& y) {
				return pnode::pack_content_less(x, y, pack_value_node{});
			});
			push_frame(n, from, false, true, std::move(alts));
			stack.back().lift = lift;
		}
	};
	auto build = [&](const pnode& root) -> tref {
		if (!root.first.nt()) return sh.leaf_at(root);
		open_node(root, SIZE_MAX);
		while (!stack.empty()) {
			size_t fi = stack.size() - 1;
			frame& f = stack[fi];
			if (f.pi < f.packs.size()) {
				const std::vector<pnode>& pack = f.packs[f.pi];
				if (f.ei < pack.size()) {
					pnode nxt = pack[f.ei++];
					trefs& out = sink_of(f.to);
					// a lifted helper gives its sink the alternatives, so
					// it stays, and the stop set drops its children
					if (sh.shaping && !(sink_lifts(f.flatten ? f.sink : fi)
						&& sh.is_ebnf(nxt)))
					{
						const size_t pi = tree_parent(fi);
						if (pi != SIZE_MAX && sh.trims_child(
							stack[pi].node, nxt)) continue;
					}
					if (!nxt.first.nt())
						out.push_back(sh.leaf_at(nxt));
					else if (auto hit = built.find(nxt); hit != built.end())
						out.push_back(hit->second);
					else if (visiting.count(nxt)) {
						f.cut = true;
						if (!sh.is_ebnf(nxt))
							out.push_back(sh.leaf_at(nxt));
					} else open_node(nxt, fi);
					continue;
				}
				if (f.lift) f.lifted.push_back(std::move(f.children));
				else if (f.amb) {
					if (auto alt = sh.make(f.node, f.children); alt)
						f.alts.push_back(alt);
				}
				if (f.amb) f.children.clear();
				f.pi++, f.ei = 0;
				continue;
			}
			tref r = nullptr;
			auto amb_of = [&](const trefs& alts) {
				bintree_amb_ = true;
				return sh.make(pnode(g.ambiguity_nt(), f.node.second),
					alts);
			};
			if (f.lift) {
				frame& s = stack[f.sink];
				s.lifts.emplace_back(s.children.size(),
					std::move(f.lifted));
			} else if (f.amb) r = amb_of(f.alts);
			else if (!f.lifts.empty()) {
				// one alternative for each choice of a pack per helper
				auto at = [&f](size_t i) {
					return f.children.begin()
						+ static_cast<std::ptrdiff_t>(i);
				};
				std::vector<size_t> pick(f.lifts.size(), 0);
				trefs alts;
				for (size_t k = 1; k != 0; ) {
					trefs ch;
					size_t from = 0;
					for (size_t h = 0; h != f.lifts.size(); ++h) {
						const auto& [pos, lp] = f.lifts[h];
						ch.insert(ch.end(), at(from), at(pos));
						ch.insert(ch.end(), lp[pick[h]].begin(),
							lp[pick[h]].end());
						from = pos;
					}
					ch.insert(ch.end(), at(from), f.children.end());
					if (auto alt = sh.make(f.node, ch); alt)
						alts.push_back(alt);
					for (k = pick.size(); k != 0; --k) {
						if (++pick[k - 1] < f.lifts[k - 1].second.size())
							break;
						pick[k - 1] = 0;
					}
				}
				r = amb_of(alts);
			} else if (!f.flatten && !f.inl) r = sh.make(f.node, f.children);
			if (r) sink_of(to_of(f.sink)).push_back(r);
			// a helper's packs depend on its sink, so only nodes are kept
			if (r && shared && !f.cut && !sh.is_ebnf(f.node))
				built.emplace(f.node, r);
			if (f.cut && fi > 0) stack[fi - 1].cut = true;
			if (f.amb && --shared == 0) built.clear();
			visiting.erase(f.node);
			stack.pop_back();
		}
		if (span_root_) span_result_ = result;
		if (result.empty()) return nullptr;
		// a span parse gives its root to a parent
		if (span_root_) return result[0];
		// a root to inline has no parent to take its terminals
		if (sh.shape && sh.to_inline(tree::get(result[0]).value))
			return sh.drop_terminals(result[0]);
		return result[0];
	};

	tref ret = report_.step(opts.measure_scopes && opts.measure_forest,
		label::build_bintree, [&] {
			return direct_ ? emit_direct(root, sh) : build(root);
		});
	if (opts.debug && use_citem_index) report_citem_sizes();

	return ret;
}

// default-mode init_forest: builds a pforest eagerly from S-items
template <typename C, typename T>
bool parser<C, T>::init_forest(pforest& f, const lit<C, T>& start_lit,
	[[maybe_unused]] const parse_options& opts)
{
	bool ret = false;
	bin_tnt.clear();
	sorted_citem.clear();
	rsorted_citem.clear();
	tid = 0;
	// set the start root node
	pnode root(start_lit, { 0, in_->tpos() });
	f.root(root);

	use_citem_index = true;
	// preprocess parser items for faster retrieval
	int preprocess_count = do_preprocess();
	if (opts.debug) {
		report_.info(messages::preprocess, {{label::size, preprocess_count}});
		report_citem_sizes();
	}

	ret = report_.step(opts.measure_scopes && opts.measure_forest,
		label::build_forest, [&] { return build_forest(f, root); });
	if (opts.debug) report_citem_sizes();
	// f.print_data(std::cout) << "\n";

	return ret;
}
template <typename C, typename T>
bool parser<C, T>::pack_less::operator()(const std::vector<pnode>& a,
	const std::vector<pnode>& b) const
{
	return std::lexicographical_compare(a.begin(), a.end(),
		b.begin(), b.end(), [](const pnode& x, const pnode& y) {
			return x.hash != y.hash ? (x.hash) < (y.hash)
				: x < y;
		});
}
// collects all possible variations of the given item's rhs while respecting the
// span of the item and stores them in the set ambset.
template <typename C, typename T>
template <typename Packs>
void parser<C, T>::sbl_chd_forest(const item& eitem,
	typename Packs::value_type& curchd, size_t xto, Packs& ambset)
{
	// walks the rhs from its last symbol, which must end at eitem.set
	size_t len = g.len(eitem.prod, eitem.con);
	if (len <= curchd.size()) {
		if (xto == eitem.from)
			ambset.insert(typename Packs::value_type(curchd.rbegin(),
				curchd.rend()));
		return;
	}
	const lit<C, T>& nxtlit =
		g[eitem.prod][eitem.con][len - 1 - curchd.size()];
	if (!nxtlit.nt()) {
		size_t from, to = xto;
		if (nxtlit.is_null()) from = xto;
		else if (xto > eitem.from
			&& in_->tat(xto - 1) == nxtlit.t()) from = xto - 1;
		else return;
		size_t lastpos = curchd.size();
		curchd.push_back(pnode(nxtlit, { from, to })),
		sbl_chd_forest(eitem, curchd, from, ambset);
		curchd.resize(lastpos);
	} else {
		auto try_item = [&](const item& v) {
			if (v.from < eitem.from) return;
			size_t lastpos = curchd.size();
			curchd.push_back(pnode(nxtlit, { v.from, xto })),
			sbl_chd_forest(eitem, curchd, v.from, ambset);
			curchd.resize(lastpos);
		};
		if (use_citem_index) {
			for (auto& v : citems(rsorted_citem, nxtlit.n(), xto))
				try_item(v);
		} else if (lr0_) {
			for (const item& v : lr0_->completed(xto, nxtlit.n(),
				eitem.from, SIZE_MAX)) try_item(v);
		} else if (pack_chart_) {
			for (const item& v : packed_items(xto, nxtlit.n(),
				eitem.from, SIZE_MAX)) try_item(v);
		} else if (xto < S.size()) {
			for (auto& v : S[xto])
				if (completed(v) && g(v.prod).n() == nxtlit.n())
					try_item(v);
		}
	}
}
template <typename C, typename T>
template <typename Packs>
bool parser<C, T>::binarize_comb(const item& eitem, Packs& ambset)
{
	std::vector<pnode> rcomb, lcomb;
	if (eitem.dot < 1) return false;
	const lit<C, T>& rightlit = g[eitem.prod][eitem.con][eitem.dot - 1];
	if (!rightlit.nt()) {
		size_t rto = eitem.set, rfrom;
		if (rightlit.is_null())
			rfrom = rto;
		else if (in_->tat(eitem.set - 1) == rightlit.t())
			rfrom = eitem.set - 1;
		else return false;
		rcomb.emplace_back(rightlit, std::array<size_t, 2>{ rfrom, rto });
	} else {
		const auto& rightit = citems(rsorted_citem, rightlit.n(),
			eitem.set);
		for (auto& it : rightit) {
			if (eitem.from <= it.from)
				rcomb.emplace_back(rightlit,
					std::array<size_t, 2>{ it.from, it.set });
		}
	}
	// many literals in rhs
	if (eitem.dot > 2) {
		//DBG(print(std::cout, eitem);)
		std::vector<lit<C, T>> v(g[eitem.prod][eitem.con].data(),
			g[eitem.prod][eitem.con].data() + eitem.dot - 1);
		//DBG(assert(bin_tnt.find(v) != bin_tnt.end());)
		auto tnt = bin_tnt.find(v);
		if (tnt == bin_tnt.end()) return false;
		const lit<C, T>& leftlit = tnt->second;
		// doing left right optimization
		for (auto& rit : rcomb)
			for (auto& it : citems_to(sorted_citem, leftlit.n(),
				eitem.from, rit.second[0]))
				ambset.insert({ pnode(leftlit,
					{ it.from, it.set }), rit });
	}
	// exact two literals in rhs
	else if (eitem.dot == 2) {
		const lit<C, T>& l = g[eitem.prod][eitem.con][eitem.dot - 2];
		if (!l.nt()) {
			size_t lfrom = eitem.from, lto;
			if (l.is_null()) lto = lfrom;
			else if (in_->tat(eitem.from) == l.t() )
				lto = eitem.from + 1;
			else return false;
			//do Left right optimisation
			for (auto& rit : rcomb)
				if (lto == rit.second[0])
					ambset.insert({ pnode(l,
						{ lfrom, lto }), rit });
		}
		else {
			for (auto& rit : rcomb)
				for (auto& it : citems_to(sorted_citem, l.n(),
					eitem.from, rit.second[0]))
					ambset.insert({ pnode(l,
						{ it.from, it.set }), rit });
		}
	}
	else {
		DBG(assert(eitem.dot == 1));
		for (auto& rit : rcomb)
			if (eitem.from == rit.second[0]) ambset.insert({ rit });
	}
	return true;
}
// Builds the packs of a derived class or inner rule from its enabled source
// productions and the character at pos, so the tree keeps its original shape.
template <typename C, typename T>
template <typename Packs>
void parser<C, T>::derived_class_packs(size_t nt, size_t pos, bool ad_allowed,
	Packs& packs) const
{
	T ch = in_->tat(pos);
	// a direct build keeps the productions, so a character makes no vector
	std::vector<size_t> own;
	const bool kept = direct_ && nt < direct_classes_.size()
		&& !direct_classes_[nt].sources.empty();
	if (kept && ad_allowed) {
		// a grammar or guard change clears direct_classes_ before a build
		auto [it, fresh] = direct_classes_[nt].child.try_emplace(ch,
			SIZE_MAX, 0);
		for (size_t p : direct_classes_[nt].sources) {
			if (!fresh || it->second.first != SIZE_MAX) break;
			if (!g.rule_prod_accepts(p, ch)) continue;
			for (size_t c = 0; c != g[p].size(); ++c)
				if (!g[p][c].neg) {
					it->second = { p, c };
					break;
				}
		}
		const auto [p, c] = it->second;
		if (p != SIZE_MAX)
			packs.insert({ pnode(g[p][c][0], { pos, pos + 1 }) });
		return;
	}
	if (!kept) own = g.enabled_source_prods(nt);
	for (size_t p : kept ? direct_classes_[nt].sources : own) {
		if (!g.rule_prod_accepts(p, ch)) continue;
		// the first positive conjunct gives the children, the others
		// are checks
		for (const lits<C, T>& cj : g[p]) {
			if (cj.neg) continue;
			packs.insert({ pnode(cj[0], { pos, pos + 1 }) });
			if (ad_allowed) return;
			break;
		}
	}
}
template <typename C, typename T>
bool parser<C, T>::is_ebnf_helper(const pnode& n) const {
	if (!n.first.nt()) return false;
	static const std::basic_string<C> prefix = from_str<C>(
		std::string("__E_"));
	return g.nt_name(n.first.n()).starts_with(prefix);
}
// default-mode build_forest — builds a pforest from a root pnode
template <typename C, typename T>
bool parser<C, T>::build_forest(pforest& f, const pnode& root0) {
	// One explicit stack replaces one C frame per child, so a long
	// repetition does not overflow the C stack.
	std::vector<pnode> stack{ root0 };
	bool built = false;
	auto is_ebnf = [this](const pnode& n) { return is_ebnf_helper(n); };
	// the nodes seen with an EBNF helper in one of their packs
	std::map<pnode, std::vector<pnode>> parents_of;
	auto holds = [&f](const pnode& parent, const pnode& child) {
		for (const pnodes& pp : f[parent])
			if (std::find(pp.begin(), pp.end(), child) != pp.end())
				return true;
		return false;
	};
	while (!stack.empty()) {
		pnode root = stack.back();
		stack.pop_back();
		if (!root.first.nt()) continue;
		if (f.contains(root)) continue;
		// a lookahead matches with zero width: one pack without children
		if (g.is_lookahead_fn(root.first.n())) {
			f[root] = pnodes_set{ pnodes{} };
			built = true;
			continue;
		}
		// A helper has no node of its own, so its parents' directive
		// decides. It is lifted only when each parent that holds it lists it.
		std::vector<pnode> listed_parents;
		bool unlisted_parent = false;
		if (is_ebnf(root))
			if (auto it = parents_of.find(root); it != parents_of.end())
				for (const pnode& pa : it->second) {
					if (!f.contains(pa) || !holds(pa, root)) continue;
					if (!is_ebnf(pa) && pa.first.nt()
						&& g.opt().nodisambig_list.count(pa.first.n()))
						listed_parents.push_back(pa);
					else unlisted_parent = true;
				}
		const bool lift = !listed_parents.empty() && !unlisted_parent;
		// std::cout << "build_forest for node: `" << root << "`" << std::endl;
		//auto& nxtset = sorted_citem[root.n()][root.second[0]];
		pnodes_set ambset, cambset;
		std::set<pnode> snodes;
		size_t last_p = SIZE_MAX, last_c = SIZE_MAX;
		auto check_allowed = [this](const pnode &cnode) {
			if (g.opt().auto_disambiguate == false) return false;
			for (auto &nt : g.opt().nodisambig_list)
				if (cnode.first.nt() && cnode.first.n() == nt)
					return false;
			return true;
		};

		bool recipe = root.second[1] == root.second[0] + 1
			&& g.uses_derived_recipe(root.first.n());
		bool cc_free = root.second[1] == root.second[0] + 1
			&& g.is_cc_fn(root.first.n())
			&& !g.cc_fns.is_derived(root.first.n())
			&& !g.is_eof_fn(root.first.n())
			&& !g.is_lookahead_fn(root.first.n());
		bool fallback = false;
		if (!recipe && cc_free)
			fallback = citems_to(sorted_citem, root.first.n(),
				root.second[0], root.second[1]).empty();
		if (recipe) {
			derived_class_packs(root.first.n(), root.second[0],
				!lift && check_allowed(root), ambset);
			snodes.insert(root);
			f[root] = ambset;
		} else if (fallback) {
			// A predefined class that a derived class replaced.
			ambset.insert({ pnode(lit<C, T>{ in_->tat(root.second[0]) },
				{ root.second[0], root.second[1] } ) });
			snodes.insert(root);
			f[root] = ambset;
		} else {
			const auto nxtset = citems_to(sorted_citem, root.first.n(),
				root.second[0], root.second[1]);
			const auto leads = any_conj ? lead_conjuncts(nxtset,
				root.first.n(), root.second[0], root.second[1])
				: std::map<size_t, size_t>{};

			for (auto& cur : nxtset) {
				// print(std::cout << "cur: ", cur) << std::endl;
				if (!gives_children(leads, cur)) continue;
				pnode cnode(completed(cur) /*&& !negative(cur)*/
					? g(cur.prod) : root.first,
					{ cur.from, cur.set });
				cambset.clear();
				bool allowed_disambg = !lift && check_allowed(cnode);
				if (o.binarize) binarize_comb(cur,
								allowed_disambg ? cambset : ambset);
				else {
					pnodes nxtlits;
					//std::cout << "\n" << cur.prod << " " << last_p << " " << ambset.size();
					sbl_chd_forest(cur, nxtlits, cur.set,
								allowed_disambg ? cambset : ambset);
				}

				// resolve ambiguity across productions, due to different earley items
				// with different prod id, and across the conjuncts of one
				// production, so that the chart order does not decide
				if (allowed_disambg) {
					const size_t cur_p = g.choice_id(cur.prod);
					if (cambset.size()) { // any new sub forest
						if (ambset.size() == 0) // first time if
							last_p = cur_p, last_c = cur.con,
							ambset = cambset;
						else {
							// get the smallest one
							if (last_p > cur_p || (last_p == cur_p
								&& last_c > cur.con))
								ambset.clear(),
								last_p = cur_p,
								last_c = cur.con,
								ambset = cambset;
						}
					}

					snodes.insert(cnode);
				}
				f[cnode] = ambset;
				//std::cout << "\n A " << cur.prod << " " << last_p << " " << ambset.size();
			}
		}

		if (!lift && snodes.size() && check_allowed(*snodes.begin())) {

			// resolve ambiguity if WITHIN production, where same production with same symbols
			// of different individual span
			cambset.clear();
			if (ambset.size()) cambset.insert(pick_best_pack(ambset));

		//std::cout <<" camb "<< cambset.size() << std::endl;
			if (snodes.size()) {
				DBG(assert(snodes.size() == 1));
				f[*snodes.begin()] = cambset;
			}
		//std::cout << gi.size() << std::endl;
		}

		if (lift && ambset.size() > 1) {
			for (const pnode& pa : listed_parents) {
				pnodes_set spliced;
				for (const pnodes& pp : f[pa]) {
					auto at = std::find(pp.begin(), pp.end(), root);
					if (at == pp.end()) { spliced.insert(pp); continue; }
					for (const pnodes& hp : ambset) {
						pnodes np(pp.begin(), at);
						np.insert(np.end(), hp.begin(), hp.end());
						np.insert(np.end(), at + 1, pp.end());
						spliced.insert(std::move(np));
					}
				}
				f[pa] = std::move(spliced);
			}
			f.g.erase(root);
		}
		const pnodes_set& chosen = (!lift && snodes.size()
			&& check_allowed(*snodes.begin())) ? cambset : ambset;
		for (auto pit = chosen.rbegin(); pit != chosen.rend(); ++pit)
			for (auto nit = pit->rbegin(); nit != pit->rend(); ++nit) {
				pnode c = *nit;
				if (c.first.nt() && is_ebnf(c))
					parents_of[c].push_back(root);
				stack.push_back(c);
			}
		built = true;
	}
	return built;
}

template <typename C, typename T>
std::basic_string<C> parser<C, T>::input::get_string() {
	if (!isstream()) return std::basic_string<C>(d, l);
	std::basic_string<C> r;
	for (int_type c; (c = sb->sbumpc()) != e;)
		r.push_back(traits_type::to_char_type(c));
	return clear(), r;
}
template <typename C, typename T>
terminal_string<T> parser<C, T>::input::get_terminals(
	std::array<size_t, 2> pos_span)
{
	return get_terminals(pos_span[0], pos_span[1]);
}
template <typename C, typename T>
terminal_string<T> parser<C, T>::input::get_terminals(
	size_t start, size_t end)
{
	if (decoder) {
		if (start > ts.size()) start = ts.size();
		if (end > ts.size()) end = ts.size();
		// iterators, since std::vector<bool> has no data()
		return terminal_string<T>(
			ts.begin() + static_cast<std::ptrdiff_t>(start),
			ts.begin() + static_cast<std::ptrdiff_t>(end));
	}
	// No decoder: Only valid when the parser's char_type and terminal_type match
	if constexpr (std::is_same_v<C, T>) {
		if (!isstream()) return terminal_string<T>(d + start,
								end - start);
		terminal_string<T> r;
		// a failed seek keeps the old position, so there is no text to read
		if (sb->pubseekpos(static_cast<std::streamoff>(start),
			std::ios_base::in) == std::streampos(std::streamoff(-1)))
				return clear(), r;
		while (end > start++) {
			const int_type c = sb->sbumpc();
			if (traits_type::eq_int_type(c, traits_type::eof())) break;
			r.push_back(traits_type::to_char_type(c));
		}
		return clear(), r;
	} else {
		return terminal_string<T>{};
	}
}

template <typename C, typename T>
std::ostream& parser<C, T>::print(std::ostream& os, const item& i) const {
	using namespace idni::term;
	os << (completed(i) ? TC(color::BRIGHT, color::GREEN)
		: i.dot == 0 ? TC.BLACK() : TC(color::BRIGHT, color::CLEAR));
	os << "(G" << (10 >= i.prod ? " " : "") << i.prod;
	if (g.conjunctive(i.prod)) os << "/" << i.con;
	else os << "  ";
	os << "• " << i.dot << " [" << i.from << ", " << i.set << "]):\t " << std::flush;
	const auto& x = g[i.prod][i.con];
	os << g(i.prod) << "\t => ";
	if (x.neg) os << "~( ";
	os << lookaround_op(x.la);
	for (size_t n = 0; n != x.size(); ++n) {
		if (n == i.dot) os << "• ";
		os << (x[n].nt() && g.is_lookahead_fn(x[n].n())
			? g.lookaround_form(x[n].n())
			: x[n].nt() && g.is_icase_literal(x[n].n())
			? g.icase_form(x[n].n())
			: x[n].to_std_string(from_cstr<C>("ε "))) << " ";
	}
	if (x.neg) os << ") ";
	if (i.dot == x.size()) os << "•";
	os << TC.CLEAR();
	return os;
}
template <typename C, typename T>
std::ostream& parser<C, T>::print(std::ostream& os, const container_t& c,
	bool only_completed) const
{
	for (const item& x : c) if (!only_completed || completed(x))
		print(os << "\t", x) << "\n";
	return os;
}

template <typename C, typename T>
std::ostream& parser<C, T>::print_S(std::ostream& os,
	bool only_completed) const
{
	for (size_t n = 0; n != S.size(); ++n) {
		os << "S["<<n<<"]:\n";
		for (const item& x : chart_items(n))
			if (!only_completed || completed(x))
				print(os << "\t", x) << "\n";
	}
	return os;
}
template<typename C, typename T>
std::ostream& parser<C, T>::print_data(std::ostream& os) const {
	os << "S:\n";
	for (size_t n = 0; n != S.size(); ++n) {
		for (auto& y : chart_items(n)) if (y.from != y.set)
			print(os << "\t " << y.prod << "/" << y.con << " \t", y)
				<< "\n";
		os << "---:\n";
	}
	os << "completed S:\n";
	for (size_t n = 0; n != S.size(); ++n) {
		for (auto& y : chart_items(n))
			if (y.from != y.set && y.dot == g.len(y.prod, y.con))
				print(os << "\t " << y.prod << " \t", y) <<"\n";
		os << "---:\n";
	}
	return os;
}

} // idni namespace
