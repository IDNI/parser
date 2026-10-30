// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <exception>
#include <limits>
#include <new>
#include <utility>

#include "diagnostics.h"
#include "term_colors.h"
#include "../parser_strings.h"


namespace idni::diagnostics {

namespace {

constexpr uint16_t severity_bits(code c) {
	return static_cast<uint16_t>(c) & 0xC000u;
}

// Tab width for diagnostics tree printing (matches project style).
constexpr size_t print_tab_width = 8;

} // namespace

constexpr bool is_error(code c) { return severity_bits(c) == 0x0000u; }
constexpr bool is_warning(code c) { return severity_bits(c) == 0x4000u; }
constexpr bool is_info(code c) { return severity_bits(c) == 0x8000u; }
// Whitelist, not range check: if a new metric tag is added to `code`,
// extend this predicate too.
constexpr bool is_metric(code c) {
	return c == code::info_micros || c == code::info_kb
		|| c == code::info_count;
}
constexpr bool is_info_message(code c) {
	return is_info(c) && !is_metric(c) && c != code::info_scope;
}


namespace detail {

/// The labels of the program codes, filled by register_codes().
inline std::unordered_map<uint16_t, const char*>& program_code_labels() {
	static std::unordered_map<uint16_t, const char*> labels;
	return labels;
}

} // namespace detail

inline const char* code_name(code c) {
	using cl = idni::parser_strings::code_label;
	using idni::parser_strings::id_t;
	id_t k = cl::none;
	switch (c) {
#define CASE(nm, s) case code::nm: k = cl::nm; break;
	CODE_LABELS(CASE)
#undef CASE
	}
	if (k == cl::none) {
		const auto& labels = detail::program_code_labels();
		if (auto it = labels.find(static_cast<uint16_t>(c));
			it != labels.end()) return it->second;
	}
	return idni::parser_strings::str_code(k).data();
}

inline sink::sink(std::ostream* os)
	: write_(os ? std::function<void(std::string_view)>(
			[os](std::string_view s) { *os << s << '\n'; })
		    : std::function<void(std::string_view)>{}) {}

inline void sink::operator()(std::string_view line) const {
	if (write_) write_(line);
}

// A size_t past int64_t's range saturates. An attr that reports an
// out-of-range value must be able to carry that value.
inline int64_t saturating_i64(size_t v) {
	return v > static_cast<size_t>(std::numeric_limits<int64_t>::max())
		? std::numeric_limits<int64_t>::max()
		: static_cast<int64_t>(v);
}

inline int64_t checked_i64(size_t v) {
	DBG(assert(v <= static_cast<size_t>(
		std::numeric_limits<int64_t>::max()));)
	return saturating_i64(v);
}

namespace detail {

struct integer_number_value {
	int64_t value;
	attr_kind kind;
};

template <typename U>
	requires std::is_integral_v<U> || std::is_enum_v<U>
integer_number_value integer_number(U value) {
	if constexpr (std::is_enum_v<U>) {
		return integer_number(static_cast<std::underlying_type_t<U>>(value));
	} else if constexpr (std::is_signed_v<U>) {
		return { static_cast<int64_t>(value), attr_kind::i64 };
	} else {
		const auto bits = static_cast<uint64_t>(value);
		return { std::bit_cast<int64_t>(bits),
			bits > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())
				? attr_kind::u64 : attr_kind::i64 };
	}
}

} // namespace detail

template <typename U>
	requires std::is_integral_v<U> || std::is_enum_v<U>
inline attr::attr(int_t key, U value) : key(key) {
	const auto n = detail::integer_number(value);
	kind = n.kind;
	this->value = n.value;
}

inline attr::attr(int_t key, double value)
	: key(key), kind(attr_kind::f64),
	  value(std::bit_cast<int64_t>(value)) {}

template <typename U>
	requires std::is_integral_v<U> || std::is_enum_v<U>
inline attr_in::attr_in(int_t k, U v) : attr_in(attr(k, v)) {}

inline report::scope_guard::scope_guard(report& r, key name,
	code tag, int_t initial_value)
	: r_(&r), idx_(r.push_scope(name, tag, initial_value)),
	  timed_(tag == code::info_micros)
{
	if (timed_) timer_.start();
}

inline report::scope_guard::scope_guard(report& r, key name,
	code tag, size_t initial_value)
	: r_(&r), idx_(r.push_scope(name, tag, checked_i64(initial_value))),
	  timed_(tag == code::info_micros)
{
	if (timed_) timer_.start();
}

inline report::scope_guard::scope_guard(scope_guard&& o) noexcept
	: r_(o.r_), idx_(o.idx_), timed_(o.timed_),
	  timer_(std::move(o.timer_))
{
	o.r_ = nullptr;
}

inline void report::scope_guard::close() {
	if (!r_) return;
	if (timed_) r_->set_node_value(idx_,
		static_cast<int64_t>(timer_.stop() * 1000));
	r_->pop_scope(idx_);
	r_ = nullptr;
}

inline report::scope_guard::~scope_guard() {
	close();
}

inline report::scope_guard report::open(key name, code tag, int_t value) {
	return scope_guard(*this, name, tag, value);
}

inline report::scope_guard report::open(key name, code tag, size_t value) {
	return scope_guard(*this, name, tag, value);
}

inline report::scope_guard report::open(std::string_view name, code tag,
	int_t value)
{
	return open(intern(name), tag, value);
}

inline report::scope_guard report::open(std::string_view name, code tag,
	size_t value)
{
	return open(intern(name), tag, value);
}

inline report::scope_guard report::open_if(bool enable, key name,
	code tag, int_t value)
{
	return enable ? open(name, tag, value) : scope_guard{};
}

inline report::scope_guard report::open_if(bool enable, key name,
	code tag, size_t value)
{
	return enable ? open(name, tag, value) : scope_guard{};
}

inline report::scope_guard report::open_if(bool enable,
	std::string_view name, code tag, int_t value)
{
	return enable ? open(intern(name), tag, value) : scope_guard{};
}

inline report::scope_guard report::open_if(bool enable,
	std::string_view name, code tag, size_t value)
{
	return enable ? open(intern(name), tag, value) : scope_guard{};
}

template <typename F>
auto report::step(bool enable, key name, F&& f) -> decltype(f()) {
	auto _ = open_if(enable, name);
	return f();
}

template <typename F>
auto report::step(bool enable, std::string_view name, F&& f)
	-> decltype(f())
{
	// Skip intern when disabled — keeps the `enable=false` path
	// allocation-free.
	if (!enable) return f();
	return step(enable, intern(name), std::forward<F>(f));
}

template <typename F>
auto report::measure(key name, F&& f) -> decltype(f()) {
	return step(true, name, std::forward<F>(f));
}

template <typename F>
auto report::measure(std::string_view name, F&& f) -> decltype(f()) {
	return step(true, name, std::forward<F>(f));
}

inline void report::reset(std::string_view root_name) {
	reset(intern(root_name));
}

inline void report::reset(key root) {
	nodes_.clear();
	attrs_.clear();
	scope_stack_.clear();
	has_error_ = false;
	out_of_memory_ = false;
	out_of_memory_printed_ = false;
	push_scope(root, code::info_scope);
}

inline void report::clear() {
	nodes_.clear();
	attrs_.clear();
	dyn_strings_.clear();
	dyn_strings_index_.reset();
	scope_stack_.clear();
	has_error_ = false;
	out_of_memory_ = false;
	out_of_memory_printed_ = false;
}

inline report::key report::intern(const char* s) {
	if (!s || !*s) return none;
	key k = idni::parser_strings::label_of(s);
	return k != none ? k : intern_dynamic(s);
}

inline report::key report::intern(std::string_view s) {
	if (s.empty()) return none;
	key k = idni::parser_strings::label_of(s);
	return k != none ? k : intern_dynamic(s);
}

// An empty string is a valid text, for example an empty attr value, so it
// gets a key like any other string.
inline report::key report::intern_dynamic(std::string_view s) {
	std::string key_str(s);
	if (!dyn_strings_index_) dyn_strings_index_.emplace();
	auto it = dyn_strings_index_->find(key_str);
	if (it != dyn_strings_index_->end()) return it->second;
	dyn_strings_.emplace_back(s);
	key id = -static_cast<key>(dyn_strings_.size());
	dyn_strings_index_->emplace(std::move(key_str), id);
	return id;
}

inline attr report::resolve(const attr_in& a) {
	attr r;
	r.key = a.key;
	r.kind = a.kind;
	r.value = a.kind == attr_kind::text ? intern_dynamic(a.text) : a.num;
	return r;
}

inline std::string_view report::str(key id) const {
	if (id > 0) return idni::parser_strings::str(id);
	if (id < 0) {
		size_t i = static_cast<size_t>(-id - 1);
		return i < dyn_strings_.size() ? dyn_strings_[i] : std::string_view{};
	}
	return {};
}

inline std::string report::format_attr_value(const attr& a) const {
	switch (a.kind) {
	case attr_kind::i64: return std::to_string(a.value);
	case attr_kind::u64:
		return std::to_string(std::bit_cast<uint64_t>(a.value));
	case attr_kind::f64: {
		// the shortest text that reads back as the same double
		std::array<char, 32> buf;
		const auto r = std::to_chars(buf.data(), buf.data() + buf.size(),
			std::bit_cast<double>(a.value));
		return std::string(buf.data(), r.ptr);
	}
	case attr_kind::text: return std::string(str(static_cast<key>(a.value)));
	}
	return {};
}

inline void report::count(key name, int_t v) {
	push_tagged(code::info_count, name, v);
}

inline void report::count(key name, size_t v) {
	push_tagged(code::info_count, name, checked_i64(v));
}

inline void report::count(std::string_view name, int_t v) {
	count(intern(name), v);
}

inline void report::count(std::string_view name, size_t v) {
	count(intern(name), v);
}

inline void report::kb(key name, int_t kilobytes) {
	DBG(assert(kilobytes >= 0);)
	push_tagged(code::info_kb, name, kilobytes);
}

inline void report::kb(key name, size_t kilobytes) {
	push_tagged(code::info_kb, name, checked_i64(kilobytes));
}

inline void report::kb(std::string_view name, int_t kilobytes) {
	kb(intern(name), kilobytes);
}

inline void report::kb(std::string_view name, size_t kilobytes) {
	kb(intern(name), kilobytes);
}

inline void report::error(code c, key msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	DBG(assert(is_error(c));)
	push_tagged(c, msg, primary, extra);
}

inline void report::error(code c, key msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	DBG(assert(is_error(c));)
	push_tagged(c, msg, checked_i64(primary), extra);
}

inline void report::error(code c, std::string_view msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	error(c, intern_dynamic(msg), primary, extra);
}

inline void report::error(code c, std::string_view msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	error(c, intern_dynamic(msg), primary, extra);
}

inline void report::warning(key msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	warning(code::warning, msg, primary, extra);
}

inline void report::warning(key msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	warning(code::warning, msg, primary, extra);
}

inline void report::warning(std::string_view msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	warning(intern_dynamic(msg), primary, extra);
}

inline void report::warning(std::string_view msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	warning(intern_dynamic(msg), primary, extra);
}

inline void report::info(key msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	info(code::info, msg, primary, extra);
}

inline void report::info(key msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	info(code::info, msg, primary, extra);
}

inline void report::info(std::string_view msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	info(intern_dynamic(msg), primary, extra);
}

inline void report::info(std::string_view msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	info(intern_dynamic(msg), primary, extra);
}

inline void report::error(code c, key msg,
	std::initializer_list<attr_in> extra)
{
	error(c, msg, 0, extra);
}

inline void report::error(code c, std::string_view msg,
	std::initializer_list<attr_in> extra)
{
	error(c, msg, 0, extra);
}

inline void report::warning(key msg, std::initializer_list<attr_in> extra) {
	warning(msg, 0, extra);
}

inline void report::warning(std::string_view msg,
	std::initializer_list<attr_in> extra)
{
	warning(msg, 0, extra);
}

inline void report::warning(code c, key msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	DBG(assert(is_warning(c));)
	push_tagged(c, msg, primary, extra);
}

inline void report::warning(code c, key msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	DBG(assert(is_warning(c));)
	push_tagged(c, msg, checked_i64(primary), extra);
}

inline void report::warning(code c, std::string_view msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	warning(c, intern_dynamic(msg), primary, extra);
}

inline void report::warning(code c, std::string_view msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	warning(c, intern_dynamic(msg), primary, extra);
}

inline void report::warning(code c, key msg,
	std::initializer_list<attr_in> extra)
{
	warning(c, msg, 0, extra);
}

inline void report::warning(code c, std::string_view msg,
	std::initializer_list<attr_in> extra)
{
	warning(c, msg, 0, extra);
}

inline void report::info(key msg, std::initializer_list<attr_in> extra) {
	info(msg, 0, extra);
}

inline void report::info(std::string_view msg,
	std::initializer_list<attr_in> extra)
{
	info(msg, 0, extra);
}

inline void report::info(code c, key msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	DBG(assert(is_info(c));)
	push_tagged(c, msg, primary, extra);
}

inline void report::info(code c, key msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	DBG(assert(is_info(c));)
	push_tagged(c, msg, checked_i64(primary), extra);
}

inline void report::info(code c, std::string_view msg, int_t primary,
	std::initializer_list<attr_in> extra)
{
	info(c, intern_dynamic(msg), primary, extra);
}

inline void report::info(code c, std::string_view msg, size_t primary,
	std::initializer_list<attr_in> extra)
{
	info(c, intern_dynamic(msg), primary, extra);
}

inline void report::info(code c, key msg,
	std::initializer_list<attr_in> extra)
{
	info(c, msg, 0, extra);
}

inline void report::info(code c, std::string_view msg,
	std::initializer_list<attr_in> extra)
{
	info(c, msg, 0, extra);
}

template <typename Other>
void report::append_impl(Other&& other) {
	constexpr bool is_rvalue = std::is_rvalue_reference_v<Other&&>;
	// a recorded out_of_memory has no node, so it goes on before the check.
	// Its line counts as printed when each side that holds it printed it.
	const bool oom_printed = (!out_of_memory_ || out_of_memory_printed_)
		&& (!other.out_of_memory_ || other.out_of_memory_printed_);
	out_of_memory_ = out_of_memory_ || other.out_of_memory_;
	out_of_memory_printed_ = out_of_memory_ && oom_printed;
	has_error_ = has_error_ || other.has_error_;
	if (other.nodes_.empty()) return;
	size_t base      = nodes_.size();
	size_t attr_base = attrs_.size();
	int32_t attach_parent = current_parent();
	size_t dyn_base = dyn_strings_.size();
	DBG(assert(attr_base + other.attrs_.size()
		<= std::numeric_limits<uint32_t>::max());)
	if constexpr (is_rvalue) {
		dyn_strings_.insert(dyn_strings_.end(),
			std::make_move_iterator(other.dyn_strings_.begin()),
			std::make_move_iterator(other.dyn_strings_.end()));
	} else {
		dyn_strings_.insert(dyn_strings_.end(),
			other.dyn_strings_.begin(),
			other.dyn_strings_.end());
	}
	// Rebuild the side index for the newly-appended dynamic strings.
	if (!other.dyn_strings_.empty() && !dyn_strings_index_)
		dyn_strings_index_.emplace();
	for (size_t i = 0; i < other.dyn_strings_.size(); ++i) {
		int_t new_id = -static_cast<int_t>(dyn_base + i + 1);
		dyn_strings_index_->emplace(dyn_strings_[dyn_base + i], new_id);
	}
	auto remap_key = [&](int_t k) -> int_t {
		if (k >= 0) return k;
		size_t i = static_cast<size_t>(-k - 1);
		if (i >= other.dyn_strings_.size()) return none;
		return -static_cast<int_t>(dyn_base + i + 1);
	};
	// Same remap as remap_key, kept in int64_t throughout so a text
	// attr value (always in range) never passes through a truncating
	// cast to int_t.
	auto remap_value = [&](int64_t v) -> int64_t {
		if (v >= 0) return v;
		size_t i = static_cast<size_t>(-v - 1);
		if (i >= other.dyn_strings_.size()) return none;
		return -static_cast<int64_t>(dyn_base + i + 1);
	};
	// reserve() allocates exactly the requested count, so growing by
	// other.nodes_.size() each call makes repeated append() quadratic.
	if (const size_t need = base + other.nodes_.size();
		nodes_.capacity() < need)
		nodes_.reserve(std::max(need, nodes_.capacity() * 2));
	for (auto n : other.nodes_) {
		if (n.parent < 0)
			n.parent = attach_parent;
		else
			n.parent += static_cast<int32_t>(base);
		if (n.attr_cnt)
			n.attr_off = static_cast<decltype(n.attr_off)>(
				n.attr_off + attr_base);
		n.key = remap_key(n.key);
		nodes_.push_back(n);
	}
	size_t attr_dst = attrs_.size();
	attrs_.insert(attrs_.end(),
		other.attrs_.begin(), other.attrs_.end());
	for (size_t i = attr_dst; i < attrs_.size(); ++i) {
		attrs_[i].key = remap_key(attrs_[i].key);
		if (attrs_[i].kind == attr_kind::text)
			attrs_[i].value = remap_value(attrs_[i].value);
	}
}

inline void report::append(const report& other) {
	append_impl(other);
}

inline void report::append(report&& other) {
	append_impl(std::move(other));
}

inline bool report::empty() const noexcept {
	return nodes_.empty() && !out_of_memory_;
}

inline bool report::has_error() const {
	return has_error_ || out_of_memory_;
}

inline void report::set_out_of_memory() noexcept {
	out_of_memory_ = true;
	has_error_ = true;
}

inline bool report::out_of_memory() const noexcept {
	return out_of_memory_;
}

inline const attr* report::find_attr(size_t node_index, key k, bool text)
	const
{
	if (node_index >= nodes_.size()) return nullptr;
	const node& n = nodes_[node_index];
	for (uint8_t i = 0; i < n.attr_cnt; ++i) {
		const attr& a = attrs_[n.attr_off + i];
		if (a.key != k) continue;
		// a u64 does not fit the int64_t of the caller
		if (a.kind == (text ? attr_kind::text : attr_kind::i64)) return &a;
	}
	return nullptr;
}

inline std::optional<int64_t> report::num_attr(size_t node_index, key k)
	const
{
	if (const attr* a = find_attr(node_index, k, false)) return a->value;
	return std::nullopt;
}

inline std::optional<std::string_view> report::text_attr(size_t node_index,
	key k) const
{
	if (const attr* a = find_attr(node_index, k, true))
		return str(static_cast<key>(a->value));
	return std::nullopt;
}

inline std::optional<int64_t> report::error_attr(key k) const {
	for (size_t i = 0; i != nodes_.size(); ++i) {
		if (!is_error(nodes_[i].tag)) continue;
		if (auto v = num_attr(i, k)) return v;
	}
	return std::nullopt;
}

inline std::optional<std::string_view> report::error_text_attr(key k) const {
	for (size_t i = 0; i != nodes_.size(); ++i) {
		if (!is_error(nodes_[i].tag)) continue;
		if (auto v = text_attr(i, k)) return v;
	}
	return std::nullopt;
}

inline std::optional<size_t> report::first_error_index() const {
	for (size_t i = 0; i != nodes_.size(); ++i)
		if (is_error(nodes_[i].tag)) return i;
	return std::nullopt;
}

inline std::string_view report::first_error_message() const {
	const auto i = first_error_index();
	if (i) return str(nodes_[*i].key);
	return out_of_memory_ ? code_name(code::out_of_memory)
		: std::string_view{};
}

inline code report::first_error_code() const {
	const auto i = first_error_index();
	if (i) return nodes_[*i].tag;
	return out_of_memory_ ? code::out_of_memory : code::unknown;
}

inline void report::demote_errors_to_warnings() {
	for (auto& n : nodes_)
		if (is_error(n.tag)) n.tag = code::warning;
	if (out_of_memory_) {
		out_of_memory_ = false;
		warning(std::string_view(code_name(code::out_of_memory)));
		// a printed line is not printed again as a warning
		nodes_.back().printed = out_of_memory_printed_;
	}
	out_of_memory_printed_ = false;
	has_error_ = false;
}

inline std::string report::format_message(size_t node_idx) const {
	if (node_idx >= nodes_.size()) return {};
	const auto& n = nodes_[node_idx];
	if (!is_error(n.tag) && !is_warning(n.tag) && !is_info_message(n.tag))
		return {};
	std::string out;
	auto msg = str(n.key);
	if (!msg.empty()) out.append(msg);
	else              out += "(unnamed)";
	std::string extras;
	auto append_extra = [&](const std::string& part) {
		if (!extras.empty()) extras += ' ';
		extras += part;
	};
	for (uint8_t i = 0; i < n.attr_cnt; ++i) {
		const auto& a = attrs_[n.attr_off + i];
		append_extra(std::string(str(a.key)) + '='
			+ format_attr_value(a));
	}
	// A producer that knows where the error is attaches label::loc, and
	// the attr loop above prints it. `value` holds whatever the producer
	// chose, and zero carries no information.
	if (n.value != 0)
		append_extra("value=" + std::to_string(n.value));
	if (!extras.empty()) out += " (" + extras + ')';
	return out;
}

inline void report::print_tree(const sinks& s, const sink_colors& tc,
	bool again) const
{
	// scope_guard::close() writes the time of a timed scope, so an open one
	// prints a stale value. The root of reset() and an untimed parent stay
	// open by design.
	DBG(for (int32_t idx : scope_stack_)
		assert(nodes_[static_cast<size_t>(idx)].tag != code::info_micros
			&& "printing a report with an open timed scope");)
	if (nodes_.empty()) return print_out_of_memory(s, tc, again);
	// Three passes over nodes_ — children index, label-width pass, value-
	// column pass — kept separate for clarity. Reports stay small enough
	// that fusing them is not worth the complexity.
	auto children = build_children();
	size_t label_w = max_label_width(children);
	auto cols = value_column_widths();
	info_row_ = 0;
	// a stack in place of recursion, so a deep report from the network
	// prints; the children go on in reverse, so they print in order
	std::vector<std::pair<size_t, size_t>> todo;
	for (size_t i = nodes_.size(); i-- != 0; )
		if (nodes_[i].parent < 0) todo.emplace_back(i, 0);
	while (!todo.empty()) {
		const auto [idx, level] = todo.back();
		todo.pop_back();
		print_node(s, children, idx, level, label_w, cols, tc, again);
		for (auto c = children[idx].rbegin(); c != children[idx].rend(); ++c)
			todo.emplace_back(*c, level + 1);
	}
	print_out_of_memory(s, tc, again);
}

inline void report::print(const sinks& s, const term::colors& tc) const {
	print_tree(s, { tc, tc, tc }, false);
}

inline sink_colors output_colors(color_mode m) {
	auto of = [m](std::FILE* f) {
		return term::colors(m == color_mode::always
			|| (m == color_mode::terminal && term::is_tty(f)));
	};
	const term::colors err = of(stderr);
	return { err, err, of(stdout) };
}

inline void report::print(const sinks& s, const sink_colors& tc) const {
	print_tree(s, tc, false);
}

inline void report::print(std::ostream& os, const term::colors& tc) const {
	print({ .error = &os, .warning = &os, .info = &os }, tc);
}

inline void report::print(const sink& s, const term::colors& tc) const {
	print({ s, s, s }, tc);
}

inline void report::print() const {
	print({ .error = &std::cerr, .warning = &std::cerr,
		.info = &std::cout });
}

inline void report::print_pending(const sinks& s,
	const term::colors& tc) const
{
	// nodes_ order is the pre-order of the tree.
	for (size_t i = 0; i < nodes_.size(); ++i) {
		const auto& n = nodes_[i];
		if (!n.printed && (is_error(n.tag) || is_warning(n.tag)))
			print_message(s, i, { tc, tc, tc });
	}
	print_out_of_memory(s, { tc, tc, tc }, false);
}

inline void report::print_pending(std::ostream& os,
	const term::colors& tc) const
{
	print_pending({ .error = &os, .warning = &os, .info = &os }, tc);
}

inline void report::print_pending(const sink& s,
	const term::colors& tc) const
{
	print_pending({ s, s, s }, tc);
}

inline void report::print_pending() const {
	print_pending({ .error = &std::cerr, .warning = &std::cerr,
		.info = &std::cout });
}

inline void report::reprint(const sinks& s, const term::colors& tc) const {
	print_tree(s, { tc, tc, tc }, true);
}

inline void report::reprint(std::ostream& os, const term::colors& tc) const {
	reprint({ .error = &os, .warning = &os, .info = &os }, tc);
}

inline void report::reprint(const sink& s, const term::colors& tc) const {
	reprint({ s, s, s }, tc);
}

inline void report::reprint() const {
	reprint({ .error = &std::cerr, .warning = &std::cerr,
		.info = &std::cout });
}

inline const std::vector<node>& report::nodes() const {
	return nodes_;
}

inline const std::vector<attr>& report::attrs() const {
	return attrs_;
}

inline void report::set_node_value(int32_t idx, int64_t v) {
	if (idx >= 0 && static_cast<size_t>(idx) < nodes_.size())
		nodes_[static_cast<size_t>(idx)].value = v;
}

inline int32_t report::current_parent() const {
	return scope_stack_.empty() ? -1 : scope_stack_.back();
}

inline int32_t report::push_scope(key name, code tag, int64_t initial_value) {
	int32_t idx = push_tagged(tag, name, initial_value);
	scope_stack_.push_back(idx);
	return idx;
}

inline void report::pop_scope(int32_t idx) {
	// LIFO requirement: an out-of-order pop leaves the outer guard's
	// scope as current. Loud in debug, silent skip in release.
	DBG(assert(scope_stack_.empty() || scope_stack_.back() == idx);)
	if (!scope_stack_.empty() && scope_stack_.back() == idx)
		scope_stack_.pop_back();
}

inline int32_t report::push_tagged(code tag, key name, int64_t v,
	std::initializer_list<attr_in> extra)
{
	return push_tagged_impl(tag, name, v, extra.begin(), extra.size());
}

inline void report::push_node(code tag, key name, int64_t value,
	const std::vector<attr_in>& extra)
{
	int32_t idx = push_tagged_impl(tag, name, value, extra.data(),
		extra.size());
	scope_stack_.push_back(idx);
}

inline void report::pop_node() {
	if (!scope_stack_.empty()) scope_stack_.pop_back();
}

inline int32_t report::push_tagged_impl(code tag, key name, int64_t v,
	const attr_in* extra, size_t extra_count)
{
	// Catches only the explicitly-unused 0xC000 band; out-of-enum
	// values inside the valid bands still pass.
	DBG(assert(severity_bits(tag) != 0xC000u);)
	if (is_error(tag)) has_error_ = true;
	node n;
	n.tag    = tag;
	n.key    = name;
	n.parent = current_parent();
	n.value  = v;
	if (extra_count) {
		DBG(assert(attrs_.size() <= std::numeric_limits<
			decltype(n.attr_off)>::max());)
		DBG(assert(extra_count <= std::numeric_limits<
			decltype(n.attr_cnt)>::max());)
		n.attr_off = static_cast<decltype(n.attr_off)>(attrs_.size());
		n.attr_cnt = static_cast<decltype(n.attr_cnt)>(extra_count);
		for (size_t i = 0; i != extra_count; ++i) {
			attr resolved = resolve(extra[i]);
			// Catches a text attr whose value is not a genuine
			// interned string key for this report.
			DBG(assert(resolved.kind != attr_kind::text
				|| (resolved.value < 0 && static_cast<size_t>(
					-(resolved.value + 1)) < dyn_strings_.size()));)
			attrs_.push_back(resolved);
		}
	}
	nodes_.push_back(n);
	return static_cast<int32_t>(nodes_.size() - 1);
}

inline std::vector<std::vector<size_t>> report::build_children() const {
	std::vector<std::vector<size_t>> children(nodes_.size());
	for (size_t i = 0; i < nodes_.size(); ++i) {
		int32_t p = nodes_[i].parent;
		if (p >= 0)
			children[static_cast<size_t>(p)].push_back(i);
	}
	return children;
}

inline size_t report::max_label_width(
	const std::vector<std::vector<size_t>>& children) const
{
	size_t best = 0;
	// every root of the forest, as a report can hold several
	std::vector<std::pair<size_t, size_t>> todo;
	for (size_t i = 0; i < nodes_.size(); ++i)
		if (nodes_[i].parent < 0) todo.emplace_back(i, 0);
	while (!todo.empty()) {
		const auto [idx, lvl] = todo.back();
		todo.pop_back();
		const auto& n = nodes_[idx];
		// Errors/warnings render flat at column 0 and don't influence
		// the info-band metric column.
		if (is_error(n.tag) || is_warning(n.tag)) {
			best = std::max(best, lvl);
			continue;
		}
		// an info message line has no value column, but its children can
		best = std::max(best, is_info_message(n.tag) ? lvl
			: lvl * print_tab_width + str(n.key).size() + 1);
		for (size_t i : children[idx])
			if (!is_error(nodes_[i].tag) && !is_warning(nodes_[i].tag))
				todo.emplace_back(i, lvl + 1);
	}
	return best;
}

inline report::value_parts report::format_value_parts(int64_t v, code c) {
	value_parts p;
	auto two_decimals = [](int64_t whole, int64_t hundredths)
	{
		char buf[41];
		std::snprintf(buf, sizeof(buf), "%lld.%02lld",
			static_cast<long long>(whole),
			static_cast<long long>(hundredths));
		return std::string(buf);
	};
	switch (c) {
	case code::info_kb: {
		auto scale_kb = [&](int64_t div, const char* unit) {
			int64_t whole = v / div;
			int64_t rem   = v % div;
			int64_t hundredths = (rem * 100 + div / 2) / div;
			if (hundredths >= 100) { ++whole; hundredths -= 100; }
			p.num  = two_decimals(whole, hundredths);
			p.unit = unit;
		};
		if (v == 0) p.num = "0", p.unit = "kb";
		else if (v < 1024)
			p.num = std::to_string(v), p.unit = "kb";
		else if (v < 1024 * 1024)
			scale_kb(1024, "Mb");
		else if (v < 1024LL * 1024 * 1024)
			scale_kb(1024LL * 1024, "Gb");
		else
			scale_kb(1024LL * 1024 * 1024, "Tb");
		break;
	}
	case code::info_micros:
		// Zero is shown as "0 ms"
		if (v == 0) p.num = "0", p.unit = "ms";
		else if (v < 1000)
			p.num = std::to_string(v), p.unit = "\u00b5s";
		else {
			// Round to hundredths of the unit, half up, with no addition
			// before a comparison: gcc -Wstrict-overflow reports that form.
			const bool ms = v < 1'000'000;
			const int64_t step = ms ? 10 : 10'000;
			const int64_t centi = v / step + (v % step >= step / 2 ? 1 : 0);
			p.num = two_decimals(centi / 100, centi % 100);
			p.unit = ms ? "ms" : "s";
		}
		break;
	default:
		p.num = std::to_string(v);
		break;
	}
	return p;
}

inline std::string report::format_value(int64_t v, code c) {
	auto p = format_value_parts(v, c);
	if (p.unit.empty()) return p.num;
	return p.num + ' ' + p.unit;
}

inline std::string report::format_time(int64_t micros) {
	return format_value(micros, code::info_micros);
}

inline report::value_columns report::value_column_widths() const {
	constexpr size_t min_value_field_width = 6;
	value_columns cols{ min_value_field_width, 0 };
	for (const auto& n : nodes_) {
		if (is_error(n.tag) || is_warning(n.tag) || is_info_message(n.tag))
			continue;
		auto p = format_value_parts(n.value, n.tag);
		cols.num_w  = std::max(cols.num_w, p.num.size());
		cols.unit_w = std::max(cols.unit_w, p.unit.size());
	}
	return cols;
}

inline std::string report::color_info_line(const node& n, size_t level,
	size_t label_w, value_columns cols, const term::colors& tc) const
{
	const bool even = (info_row_ & 1) != 0;
	++info_row_;
	auto label_fg = [&]() -> std::string {
		return even ? tc.DIM() : tc.DEFAULT();
	};
	auto metric_fg = [&](code c) -> std::string {
		if (c == code::info_kb)
			return even ? tc.CYAN() : tc.LIGHT_CYAN();
		if (c == code::info_count)
			return even ? tc.DARK_GRAY() : tc.LIGHT_GRAY();
		return label_fg();
	};
	std::string line(level, '\t');
	auto key = str(n.key);
	line += label_fg() + std::string(key) + ':' + tc.CLEAR();
	// A root-level info_micros node with value=0 is the structural
	// marker pushed by reset(); it has no measured time, so suppress
	// the value/unit columns (and their label padding) to avoid the
	// misleading "0 ms" noise.
	const bool suppress_value =
		level == 0 && n.value == 0
		&& (n.tag == code::info_micros
		 || n.tag == code::info_scope);
	if (!suppress_value) {
		size_t pos = level * print_tab_width + key.size() + 1;
		if (pos < label_w) line.append(label_w - pos, ' ');
		line += ' ';
		auto p = format_value_parts(n.value, n.tag);
		auto val_fg = metric_fg(n.tag);
		if (p.num.size() < cols.num_w)
			line.append(cols.num_w - p.num.size(), ' ');
		line += val_fg + p.num + tc.CLEAR();
		if (!p.unit.empty()) {
			line += ' ';
			if (p.unit.size() < cols.unit_w)
				line.append(cols.unit_w - p.unit.size(), ' ');
			line += val_fg + p.unit + tc.CLEAR();
		}
	}
	if (n.attr_cnt > 0) {
		line += ' ';
		line += tc.DIM();
		line += '(';
		for (uint8_t i = 0; i < n.attr_cnt; ++i) {
			const auto& a = attrs_[n.attr_off + i];
			if (i) line += ' ';
			line += std::string(str(a.key));
			line += '=';
			line += format_attr_value(a);
		}
		line += ')';
		line += tc.CLEAR();
	}
	return line;
}

inline void report::print_out_of_memory(const sinks& s,
	const sink_colors& tc, bool again) const
{
	if (!out_of_memory_ || (out_of_memory_printed_ && !again)) return;
	s.error(tc.error.RED() + code_name(code::out_of_memory)
		+ tc.error.CLEAR());
	out_of_memory_printed_ = true;
}

inline void report::print_message(const sinks& s, size_t idx,
	const sink_colors& tc) const
{
	const auto& n = nodes_[idx];
	if (is_error(n.tag))
		s.error(tc.error.RED() + format_message(idx) + tc.error.CLEAR());
	else
		s.warning(tc.warning.YELLOW() + format_message(idx)
			+ tc.warning.CLEAR());
	n.printed = true;
}

inline void report::print_node(const sinks& s,
	const std::vector<std::vector<size_t>>& children, size_t idx,
	size_t level, size_t label_w, value_columns cols,
	const sink_colors& tc, bool again) const
{
	const auto& n = nodes_[idx];
	if (is_error(n.tag) || is_warning(n.tag)) {
		if (again || !n.printed) print_message(s, idx, tc);
	} else if (is_info_message(n.tag)) {
		s.info(std::string(level, '\t') + format_message(idx));
	} else if (n.tag == code::info_scope
		&& children[idx].empty()) {
		// silent container with nothing to show — skip
	} else {
		s.info(color_info_line(n, level, label_w, cols, tc.info));
	}
}

inline std::ostream& operator<<(std::ostream& os, const report& r) {
	r.reprint(os);
	return os;
}

template <typename T>
result<T> result<T>::named(std::string_view name) {
	result r;
	r.diag_rep_.reset(name);
	return r;
}

template <typename T>
result<T>::result(result&& other) noexcept
	: value_(std::move(other.value_)),
	  diag_rep_(std::move(other.diag_rep_)) {}

template <typename T>
result<T>& result<T>::operator=(result&& other) noexcept {
	if (this != &other) {
		value_    = std::move(other.value_);
		diag_rep_ = std::move(other.diag_rep_);
	}
	return *this;
}

template <typename T>
result<T>::result(typename result<T>::stored_t value)
	requires(!std::is_void_v<T>)
	: value_(std::move(value)) {}

template <typename T>
template <typename U>
result<T>::result(U&& text)
	requires(std::is_same_v<T, std::string>
		&& std::is_convertible_v<U&&, std::string_view>
		&& !std::is_same_v<std::remove_cvref_t<U>, std::string>)
	: value_(std::string(std::string_view(std::forward<U>(text)))) {}

template <typename T>
result<T>::result(typename result<T>::diagnostics_report rep)
	: diag_rep_(std::move(rep)) {
	this->enforce_error_no_value_invariant();
}

template <typename T>
result<T>::~result() = default;

template <typename T>
bool result<T>::has_value() const {
	// A void result stores no value; success is the absence of an error.
	if constexpr (std::is_void_v<T>) return !diag_rep_.has_error();
	else return value_.has_value();
}

template <typename T>
typename result<T>::stored_t& result<T>::value() &
	requires(!std::is_void_v<T>) {
	return value_.value();
}

template <typename T>
const typename result<T>::stored_t& result<T>::value() const&
	requires(!std::is_void_v<T>) {
	return value_.value();
}

template <typename T>
typename result<T>::stored_t&& result<T>::value() &&
	requires(!std::is_void_v<T>) {
	return std::move(value_.value());
}

template <typename T>
typename result<T>::stored_t& result<T>::emplace(
	typename result<T>::stored_t&& v)
	requires(!std::is_void_v<T>) {
	DBG(assert(!diag_rep_.has_error()
		&& "emplace on errored result silently drops the value");)
	value_.emplace(std::move(v));
	this->enforce_error_no_value_invariant();
	return value();
}

template <typename T>
template <typename... Args>
typename result<T>::stored_t& result<T>::emplace(Args&&... args)
	requires(!std::is_void_v<T>) {
	DBG(assert(!diag_rep_.has_error()
		&& "emplace on errored result silently drops the value");)
	value_.emplace(std::forward<Args>(args)...);
	this->enforce_error_no_value_invariant();
	return value();
}

template <typename T>
template <typename U>
result<T>& result<T>::operator=(U&& v)
	requires(!std::is_void_v<T>) {
	DBG(assert(!diag_rep_.has_error()
		&& "assigning to an errored result silently drops the value");)
	value_.emplace(std::forward<U>(v));
	this->enforce_error_no_value_invariant();
	return *this;
}

template <typename T>
template <typename U>
result<T>&& result<T>::with_value(U&& v)
	requires(!std::is_void_v<T>) {
	*this = std::forward<U>(v);
	return std::move(*this);
}

template <typename T>
template <typename U>
result<T>&& result<T>::with_assert_check_value(U&& v)
	requires(!std::is_void_v<T>) {
	*this = std::forward<U>(v);
	DBG(assert(this->is_well_formed());)
	return std::move(*this);
}

template <typename T>
result<T>&& result<T>::with_value() requires(std::is_void_v<T>) {
	value_.emplace();
	this->enforce_error_no_value_invariant();
	return std::move(*this);
}

template <typename T>
result<T>&& result<T>::with_assert_check_value() requires(std::is_void_v<T>) {
	value_.emplace();
	this->enforce_error_no_value_invariant();
	DBG(assert(this->is_well_formed());)
	return std::move(*this);
}

template <typename T>
void result<T>::clear_value() requires(!std::is_void_v<T>) {
	value_.reset();
}

template <typename T>
typename result<T>::stored_t& result<T>::operator*() &
	requires(!std::is_void_v<T> && !std::is_pointer_v<T>)
{
	return value();
}

template <typename T>
const typename result<T>::stored_t& result<T>::operator*() const&
	requires(!std::is_void_v<T> && !std::is_pointer_v<T>)
{
	return value();
}

template <typename T>
typename result<T>::stored_t&& result<T>::operator*() &&
	requires(!std::is_void_v<T> && !std::is_pointer_v<T>)
{
	return std::move(value());
}

template <typename T>
typename result<T>::stored_t* result<T>::operator->()
	requires(!std::is_void_v<T> && !std::is_pointer_v<T>)
{
	return &value();
}

template <typename T>
const typename result<T>::stored_t* result<T>::operator->() const
	requires(!std::is_void_v<T> && !std::is_pointer_v<T>)
{
	return &value();
}

template <typename T>
typename result<T>::diagnostics_report& result<T>::report() & {
	return diag_rep_;
}

template <typename T>
const typename result<T>::diagnostics_report&
result<T>::report() const& {
	return diag_rep_;
}

template <typename T>
typename result<T>::diagnostics_report&& result<T>::report() && {
	return std::move(diag_rep_);
}

template <typename T>
void result<T>::error(code c, std::string_view msg, int_t primary,
		      std::initializer_list<attr_in> extra) {
	diag_rep_.error(c, msg, primary, extra);
	this->enforce_error_no_value_invariant();
}

template <typename T>
void result<T>::error(code c, std::string_view msg, size_t primary,
		      std::initializer_list<attr_in> extra) {
	diag_rep_.error(c, msg, primary, extra);
	this->enforce_error_no_value_invariant();
}

template <typename T>
result<T>&& result<T>::with_error(code c, std::string_view msg, int_t primary,
		      std::initializer_list<attr_in> extra) {
	error(c, msg, primary, extra);
	return std::move(*this);
}

template <typename T>
result<T>&& result<T>::with_assert_check_error(code c, std::string_view msg, int_t primary,
		      std::initializer_list<attr_in> extra) {
	error(c, msg, primary, extra);
	DBG(assert(this->is_well_formed());)
	return std::move(*this);
}

template <typename T>
result<T>&& result<T>::with_error(code c, std::string_view msg, size_t primary,
		      std::initializer_list<attr_in> extra) {
	error(c, msg, primary, extra);
	return std::move(*this);
}

template <typename T>
result<T>&& result<T>::with_assert_check_error(code c, std::string_view msg, size_t primary,
		      std::initializer_list<attr_in> extra) {
	error(c, msg, primary, extra);
	DBG(assert(this->is_well_formed());)
	return std::move(*this);
}

template <typename T>
result<T>&& result<T>::with_error(code c) {
	return with_error(c, code_name(c));
}

template <typename T>
result<T>&& result<T>::with_assert_check_error(code c) {
	return with_assert_check_error(c, code_name(c));
}

template <typename T>
void result<T>::warning(std::string_view msg, int_t primary,
			std::initializer_list<attr_in> extra) {
	diag_rep_.warning(msg, primary, extra);
}

template <typename T>
void result<T>::warning(std::string_view msg, size_t primary,
			std::initializer_list<attr_in> extra) {
	diag_rep_.warning(msg, primary, extra);
}

template <typename T>
void result<T>::info(std::string_view msg, int_t primary,
		     std::initializer_list<attr_in> extra) {
	diag_rep_.info(msg, primary, extra);
}

template <typename T>
void result<T>::info(std::string_view msg, size_t primary,
		     std::initializer_list<attr_in> extra) {
	diag_rep_.info(msg, primary, extra);
}

template <typename T>
void result<T>::error(code c, std::string_view msg,
		      std::initializer_list<attr_in> extra) {
	error(c, msg, 0, extra);
}

template <typename T>
result<T>&& result<T>::with_error(code c, std::string_view msg,
		      std::initializer_list<attr_in> extra) {
	error(c, msg, extra);
	return std::move(*this);
}

template <typename T>
result<T>&& result<T>::with_assert_check_error(code c, std::string_view msg,
		      std::initializer_list<attr_in> extra) {
	error(c, msg, extra);
	DBG(assert(this->is_well_formed());)
	return std::move(*this);
}

template <typename T>
void result<T>::warning(std::string_view msg,
			std::initializer_list<attr_in> extra) {
	warning(msg, 0, extra);
}

template <typename T>
void result<T>::info(std::string_view msg,
		     std::initializer_list<attr_in> extra) {
	info(msg, 0, extra);
}

template <typename T>
bool result<T>::has_error() const {
	return diag_rep_.has_error();
}

template <typename T>
void result<T>::print(std::ostream& os) const {
	if (!diag_rep_.empty()) diag_rep_.print(os);
}

template <typename T>
void result<T>::print(const sink& s) const {
	if (!diag_rep_.empty()) diag_rep_.print(s);
}

template <typename T>
void result<T>::print(const sinks& s) const {
	if (!diag_rep_.empty()) diag_rep_.print(s);
}

template <typename T>
void result<T>::print() const {
	if (!diag_rep_.empty()) diag_rep_.print();
}

template <typename T>
void result<T>::print_pending(std::ostream& os) const {
	diag_rep_.print_pending(os);
}

template <typename T>
void result<T>::print_pending(const sink& s) const {
	diag_rep_.print_pending(s);
}

template <typename T>
void result<T>::print_pending(const sinks& s) const {
	diag_rep_.print_pending(s);
}

template <typename T>
void result<T>::print_pending() const {
	diag_rep_.print_pending();
}

template <typename T>
void result<T>::reprint(std::ostream& os) const {
	if (!diag_rep_.empty()) diag_rep_.reprint(os);
}

template <typename T>
void result<T>::reprint(const sink& s) const {
	if (!diag_rep_.empty()) diag_rep_.reprint(s);
}

template <typename T>
void result<T>::reprint(const sinks& s) const {
	if (!diag_rep_.empty()) diag_rep_.reprint(s);
}

template <typename T>
void result<T>::reprint() const {
	if (!diag_rep_.empty()) diag_rep_.reprint();
}

template <typename T>
bool result<T>::print_and_ok() const {
	print();
	return has_value();
}

template <typename T>
bool result<T>::print_and_ok(std::ostream& os) const {
	print(os);
	return has_value();
}

template <typename T>
bool result<T>::print_and_ok(const sink& s) const {
	print(s);
	return has_value();
}

template <typename T>
bool result<T>::print_and_ok(const sinks& s) const {
	print(s);
	return has_value();
}

template <typename T>
bool result<T>::is_well_formed() const {
	return has_value() || diag_rep_.has_error();
}

template <typename T>
typename result<T>::scope_guard result<T>::open_if(bool enable,
	report::key name, code tag, int_t value)
{
	return diag_rep_.open_if(enable, name, tag, value);
}

template <typename T>
typename result<T>::scope_guard result<T>::open_if(bool enable,
	report::key name, code tag, size_t value)
{
	return diag_rep_.open_if(enable, name, tag, value);
}

template <typename T>
typename result<T>::scope_guard result<T>::open_if(bool enable,
	std::string_view name, code tag, int_t value)
{
	return diag_rep_.open_if(enable, name, tag, value);
}

template <typename T>
typename result<T>::scope_guard result<T>::open_if(bool enable,
	std::string_view name, code tag, size_t value)
{
	return diag_rep_.open_if(enable, name, tag, value);
}

template <typename T>
typename result<T>::scope_guard result<T>::open(report::key name, code tag,
	int_t value)
{
	return diag_rep_.open(name, tag, value);
}

template <typename T>
typename result<T>::scope_guard result<T>::open(report::key name, code tag,
	size_t value)
{
	return diag_rep_.open(name, tag, value);
}

template <typename T>
typename result<T>::scope_guard result<T>::open(std::string_view name,
	code tag, int_t value)
{
	return diag_rep_.open(name, tag, value);
}

template <typename T>
typename result<T>::scope_guard result<T>::open(std::string_view name,
	code tag, size_t value)
{
	return diag_rep_.open(name, tag, value);
}

template <typename T>
template <typename F>
auto result<T>::step(bool enable, report::key name, F&& f) -> decltype(f()) {
	return diag_rep_.step(enable, name, std::forward<F>(f));
}

template <typename T>
template <typename F>
auto result<T>::step(bool enable, std::string_view name, F&& f)
	-> decltype(f())
{
	return diag_rep_.step(enable, name, std::forward<F>(f));
}

template <typename T>
template <typename F>
auto result<T>::measure(report::key name, F&& f) -> decltype(f()) {
	return diag_rep_.measure(name, std::forward<F>(f));
}

template <typename T>
template <typename F>
auto result<T>::measure(std::string_view name, F&& f) -> decltype(f()) {
	return diag_rep_.measure(name, std::forward<F>(f));
}

template <typename T>
void result<T>::append(typename result<T>::diagnostics_report&& child) {
	diag_rep_.append(std::move(child));
	this->enforce_error_no_value_invariant();
}

template <typename T>
template <typename U>
result<T>& result<T>::merge(result<U>&& child) {
	diag_rep_.append(std::move(child.diag_rep_));
	this->enforce_error_no_value_invariant();
	return *this;
}

template <typename T>
template <typename U>
result<T>& result<T>::operator<<(result<U>&& child) {
	return merge(std::move(child));
}

template <typename T>
bool result<T>::merge_ok(result<void>&& child) {
	const bool ok = child.has_value();
	diag_rep_.append(std::move(child.diag_rep_));
	this->enforce_error_no_value_invariant();
	return ok;
}

template <typename T>
template <typename U>
std::optional<U> result<T>::merge_take(result<U>&& child)
	requires(!std::is_void_v<U>) {
	std::optional<U> v;
	if (child.has_value()) v.emplace(std::move(child).value());
	merge(std::move(child));
	return v;
}

template <typename T>
template <typename U>
std::optional<U> result<T>::take_or_error(result<U>&& child,
	code c, std::string_view msg)
	requires(!std::is_void_v<U>)
{
	const bool child_well_formed = child.is_well_formed();

	std::optional<U> v;
	if (child.has_value())
		v.emplace(std::move(child).value());

	merge(std::move(child));

	// Child errors already propagated through merge(). Only synthesize an
	// error for the malformed child state: no value and no error.
	if (!v && !child_well_formed && !has_error())
		error(c, msg);

	return v;
}

template <typename T>
template <typename U>
std::optional<U> result<T>::take_or_error(result<U>&& child,
	code c, std::string_view msg, std::initializer_list<attr_in> extra)
	requires(!std::is_void_v<U>)
{
	const bool child_well_formed = child.is_well_formed();

	std::optional<U> v;
	if (child.has_value())
		v.emplace(std::move(child).value());

	merge(std::move(child));

	// Child errors already propagated through merge(). Only synthesize an
	// error for the malformed child state: no value and no error.
	if (!v && !child_well_formed && !has_error())
		error(c, msg, extra);

	return v;
}

template <typename T>
template <typename U>
result<U> result<T>::carry_report(result<U>&& r) {
	diag_rep_.append(std::move(r.diag_rep_));
	r.diag_rep_ = std::move(diag_rep_);
	return std::move(r);
}

template <typename T>
template <typename F>
auto result<T>::and_then(F&& f) &&
	-> std::invoke_result_t<F, typename result<T>::stored_t&&>
	requires(!std::is_void_v<T>) {
	using R = std::invoke_result_t<F, typename result<T>::stored_t&&>;
	using U = typename R::value_type;
	if (has_value())
		return carry_report(
			std::invoke(std::forward<F>(f), std::move(*this).value()));
	return result<U>(std::move(diag_rep_));
}

template <typename T>
template <typename F>
auto result<T>::transform(F&& f) &&
	-> result<std::invoke_result_t<F, typename result<T>::stored_t&&>>
	requires(!std::is_void_v<T>)
{
	using U = std::invoke_result_t<F, typename result<T>::stored_t&&>;
	if (has_value()) {
		result<U> r;
		r = std::invoke(std::forward<F>(f), std::move(*this).value());
		return carry_report(std::move(r));
	}
	return result<U>(std::move(diag_rep_));
}

template <typename T>
template <typename F>
result<T> result<T>::or_else(F&& f) && {
	if (has_value()) return std::move(*this);
	result<T> alt = std::invoke(std::forward<F>(f), diag_rep_);
	if (alt.has_value()) diag_rep_.demote_errors_to_warnings();
	return carry_report(std::move(alt));
}

template <typename T>
typename result<T>::stored_t result<T>::value_or(
	typename result<T>::stored_t fallback) &&
	requires(!std::is_void_v<T>) {
	return has_value() ? std::move(*this).value() : std::move(fallback);
}

// Invariant: a result holding an error carries no value. If both are present
// after a mutation, the value is dropped silently.
template <typename T>
void result<T>::enforce_error_no_value_invariant() {
	if (value_.has_value() && diag_rep_.has_error()) value_.reset();
}

template <typename T>
result<T> fail(struct report rep) {
	return result<T>(std::move(rep));
}

template <typename T>
result<T> error(code c, std::string_view msg, int_t primary,
		std::initializer_list<attr_in> extra) {
	report r;
	r.error(c, msg, primary, extra);
	return fail<T>(std::move(r));
}

template <typename T>
result<T> error(code c, std::string_view msg, size_t primary,
		std::initializer_list<attr_in> extra) {
	report r;
	r.error(c, msg, primary, extra);
	return fail<T>(std::move(r));
}

template <typename T, typename U>
result<T> forward_as(result<U>&& src, T value) {
	const bool ok = src.has_value();
	result<T> r;
	if (ok) r = std::move(value);
	r.append(std::move(src).report());
	return r;
}

template <typename T>
T exit_on_fail(result<T>&& r, int exit_code, std::ostream& os)
{
	if (!r.print_and_ok(os)) std::exit(exit_code);
	// A void result has no value to return; print_and_ok already read its
	// success state.
	if constexpr (std::is_void_v<T>) return;
	else return std::move(r).value();
}

#ifdef __cpp_exceptions
namespace detail {

// A failed allocation can leave a part of a node, so the error goes into a
// report of its own first. A default result allocates nothing (not so with
// MSVC iterator debug), so the fixed field takes the failure.
template <typename T>
result<T> guarded_error(code c, std::string_view message,
	const char* what) noexcept
{
	using label = idni::parser_strings::label;
	try {
		report rep;
		if (what) rep.error(c, message,
			{ { label::reason, std::string_view(what) } });
		else rep.error(c, message);
		return result<T>(std::move(rep));
	} catch (...) {}
	result<T> r;
	r.report().set_out_of_memory();
	return r;
}

} // namespace detail
#endif // __cpp_exceptions

template <typename T, typename F>
result<T> guarded(F&& fn, [[maybe_unused]] code c,
	[[maybe_unused]] std::string_view message) noexcept
{
	static_assert(std::is_same_v<std::invoke_result_t<F>, result<T>>,
		"fn returns the result<T> of guarded<T>");
#ifdef __cpp_exceptions
	try {
		return std::invoke(std::forward<F>(fn));
	} catch (const std::bad_alloc&) {
		return detail::guarded_error<T>(code::out_of_memory,
			code_name(code::out_of_memory), nullptr);
	} catch (const std::exception& e) {
		return detail::guarded_error<T>(c, message, e.what());
	} catch (...) {
		return detail::guarded_error<T>(c, message, nullptr);
	}
#else
	// -fno-exceptions rejects try, and a throw in fn ends the program.
	return std::invoke(std::forward<F>(fn));
#endif
}

} // namespace idni::diagnostics
