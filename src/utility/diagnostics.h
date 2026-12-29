// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__DIAGNOSTICS_H__
#define __IDNI__PARSER__UTILITY__DIAGNOSTICS_H__

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <variant>
#include <vector>

#include "term_colors.h"

#include "defs.h"
#include "measure.h"

/// Reports of diagnostic nodes, results that carry a value and a report,
/// and the codes that tag the nodes.
namespace idni::diagnostics {

/// Discriminated tag for a @ref node. A node's role *and* (for metrics) its
/// unit are determined by which tag value it carries.
///
/// Layout: top two bits of @c uint16_t (mask @c 0xC000) encode severity.
///   00  0x0000..0x3FFF  errors
///   01  0x4000..0x7FFF  warnings
///   10  0x8000..0xBFFF  info
///   11  0xC000..0xFFFF  unused
/// Metric tags (@ref code::info_micros, @ref code::info_kb,
/// @ref code::info_count) sit at the start of the info band; @ref is_metric
/// tells them apart from a plain @ref code::info.
///
/// Timed scopes use @ref code::info_micros — a scope is just an @c info_micros node that
/// happens to have children attached. The structural role is determined by
/// the parent/child graph, not the tag.
enum class code : uint16_t {
	unknown                  = 0,
	invalid_argument         = 1,
	internal_error           = 2,
	io_error                 = 3,
	type_error               = 4,
	unsupported_operation    = 5,
	invalid_state            = 6,
	not_found                = 7,
	missing_type_information = 8,
	invalid_input_stream     = 9,
	invalid_output_stream    = 10,
	invalid_memory_access    = 11,
	out_of_range             = 12,
	unsat                    = 13,
	solver_error             = 14,
	parse_error              = 15,
	runtime_error            = 16,
	unknown_char_class       = 17,
	no_grammar               = 18,
	server_path              = 19,
	invalid_utf8             = 20,
	out_of_memory            = 21,
	entropy_unavailable      = 22,
	locked                   = 23,
	link_refused             = 24,
	/// The caller asked a running step to stop, for example a read.
	stopped                  = 25,

	// 01 band — warnings
	/// A warning message.
	warning                  = 0x4000,

	// 10 band — info message plus metric unit tags
	/// A unit-less informational message.
	info                     = 0x8000,
	/// Time in microseconds, auto-scaled to µs / ms / s on print. Timed
	/// scopes use this tag.
	info_micros              = 0x8001,
	/// Memory in kilobytes.
	info_kb                  = 0x8002,
	/// A counter, dimensionless.
	info_count               = 0x8003,
	/// A structural container. It prints nothing when it has no children.
	info_scope               = 0x8004,
	// Adding a new metric tag: extend is_metric() (whitelist, not
	// range check) and CODE_LABELS in parser_strings.h.
};

constexpr bool is_error(code c);
constexpr bool is_warning(code c);
constexpr bool is_info(code c);
/// True for an info node that is no metric and no scope. Such a node prints
/// as a message line.
constexpr bool is_info_message(code c);
/// True for a metric tag: @ref code::info_micros, @ref code::info_kb or
/// @ref code::info_count.
constexpr bool is_metric(code c);

/// Human-readable sentence-form label for @p c (e.g. "Parse error.",
/// "Unknown character class."). Capitalized first word, trailing
/// period. Strings live in the `CODE_LABELS` table of `parser_strings.h`
/// and are looked up via `idni::parser_strings::str_code`.
/// This is the form emitted as the `message` field by
/// `idni::format::json::print` when called with print_names = true.
/// Returns the label that register_codes() gave a program code, and an
/// empty string for any other value outside the @ref code enum.
const char* code_name(code c);

/// Single output slot for one severity band. Accepts either a stream
/// pointer (the common case) or any callable taking a string_view
/// (for adapters such as boost::log macros wrapped in a lambda).
/// A default-constructed sink is empty and silently drops its lines.
struct sink {
	sink() = default;
	sink(std::ostream* os);
	template <typename F,
		typename = std::enable_if_t<
			!std::is_convertible_v<F&&, std::ostream*>>>
	sink(F&& f) : write_(std::forward<F>(f)) {}
	explicit operator bool() const noexcept { return bool(write_); }
	void operator()(std::string_view line) const;
private:
	std::function<void(std::string_view)> write_;
};

/// Three sinks, one per severity band. Default-constructed sinks
/// are no-ops, so partial literals such as `sinks{.error = &cerr}`
/// are fine.
struct sinks {
	sink error;     // indent 0, one call per error node
	sink warning;   // indent 0, one call per warning node
	sink info;      // tab-indented per tree depth; info+metric+scope
};

/// One color set per band of @ref sinks, since the bands can go to
/// streams of which only one is a terminal.
struct sink_colors {
	term::colors error;
	term::colors warning;
	term::colors info;
};

/// Which outputs of a program have colors.
enum class color_mode {
	off,      // no output
	terminal, // only an output that is a terminal
	always,   // each output, a pipe included
};

/// The colors of the outputs of a program in mode @p m: errors and
/// warnings on stderr, info on stdout.
sink_colors output_colors(color_mode m);

int64_t checked_i64(uint64_t v);
int64_t saturating_i64(uint64_t v);

/// The kind of the value of an attr.
enum class attr_kind : uint8_t {
	i64,  ///< a signed integer
	u64,  ///< an unsigned integer above INT64_MAX, its bits in value
	f64,  ///< a double, its bits in value
	text, ///< the id of a text that the report interned
};

/// The value of a label. value holds the bits of a number or the text id,
/// and kind tells which, so each 64-bit integer and each double is exact.
struct attr {
	int_t     key   = 0;
	attr_kind kind  = attr_kind::i64;
	int64_t   value = 0;

	attr() = default;
	/// i64, or u64 for an unsigned value above INT64_MAX.
	template <typename U>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	attr(int_t key, U value);
	attr(int_t key, double value);
};

// The report keeps its attrs in one array and copies them as bytes.
static_assert(sizeof(attr) == 16);
static_assert(std::is_trivially_copyable_v<attr>);

/// An attribute as written at a call site. The report interns a text
/// value when it records the node, so a caller never interns one by hand.
/// Any label, also a runtime label, takes a value of any kind.
struct attr_in {
	int_t            key;
	attr_kind        kind = attr_kind::i64;
	int64_t          num = 0;
	std::string_view text;

	template <typename U>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	attr_in(int_t k, U v);
	attr_in(int_t k, double v) : attr_in(attr(k, v)) {}
	/// The report interns @p v when it records the node.
	attr_in(int_t k, std::string_view v)
		: key(k), kind(attr_kind::text), text(v) {}
	/// @p a holds a number. A text id belongs to the report of @p a.
	attr_in(const attr& a) : key(a.key), kind(a.kind), num(a.value) {}
};

struct node {
	code      tag      = code::unknown;
	int_t     key      = 0;
	int32_t   parent   = -1;
	int64_t   value    = 0;
	uint32_t  attr_off = 0;
	uint8_t   attr_cnt = 0;
	// Every print is const and marks the error and warning lines it wrote.
	mutable bool printed = false;
};

struct report {
	using key = idni::int_t;
	static constexpr key none = 0;

	/// RAII handle for an open scope; dtor pops the node.
	/// @ref code::info_micros records elapsed µs; move-only, destroy LIFO.
	struct scope_guard {
		scope_guard() = default;  // disabled / no-op

		template <typename U = int>
			requires std::is_integral_v<U> || std::is_enum_v<U>
		scope_guard(report& r, key name,
			code tag = code::info_micros,
			U initial_value = 0);
		scope_guard(scope_guard&& o) noexcept;
		scope_guard(const scope_guard&)            = delete;
		scope_guard& operator=(const scope_guard&) = delete;
		// Move-assign would need to close the LHS scope first, but pop_scope
		// is LIFO - the LHS is rarely the stack top, so this is unsafe to add
		// without a stricter contract. Move-construct alone covers our uses.
		scope_guard& operator=(scope_guard&&)      = delete;
		~scope_guard();

		/// Finalize the scope now instead of at destruction. Idempotent:
		/// the destructor calls this too.
		void close();
	private:
		report*                r_     = nullptr;
		int32_t                idx_   = -1;
		bool                   timed_ = false;
		measures::steady_timer timer_;
	};

	/// Open a parent scope. Tag-driven: @ref code::info_micros auto-times via
	/// RAII; other tags push the @p value untouched. Returns a
	/// @ref scope_guard that pops on destruction.
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] scope_guard open(key name,
		code tag = code::info_micros, U value = 0);
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] scope_guard open(std::string_view name,
		code tag = code::info_micros, U value = 0);

	/// Like @ref open but conditional. Disabled returns a no-op guard.
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] scope_guard open_if(bool enable, key name,
		code tag = code::info_micros, U value = 0);
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] scope_guard open_if(bool enable,
		std::string_view name,
		code tag = code::info_micros, U value = 0);

	/// Run @p f in a timed scope @p name when @p enable is true, and return
	/// what @p f returns.
	template <typename F>
	auto step(bool enable, key name, F&& f) -> decltype(f());
	template <typename F>
	auto step(bool enable, std::string_view name, F&& f) -> decltype(f());

	/// Sugar for @c step(true, name, f) — an always-enabled timed scope
	/// around @p f, closed before this call returns.
	template <typename F>
	auto measure(key name, F&& f) -> decltype(f());
	template <typename F>
	auto measure(std::string_view name, F&& f) -> decltype(f());

	/// Drop nodes and attrs and push a fresh root. Keeps interned
	/// dynamic strings so re-interning the same name across resets is
	/// cheap; use @ref clear to drop them too.
	void reset(std::string_view root_name = "root");
	void reset(key root);
	/// Like @ref reset but also drops the dynamic-string table.
	void clear();

	key intern(const char* s);
	key intern(std::string_view s);
	key intern_dynamic(std::string_view s);
	std::string_view str(key id) const;

	template <typename U>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void count(key name, U v);
	template <typename U>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void count(std::string_view name, U v);

	template <typename U>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void kb(key name, U kilobytes);
	template <typename U>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void kb(std::string_view name, U kilobytes);

	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void error(code c, key msg, U primary = 0,
		   std::initializer_list<attr_in> extra = {});
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void error(code c, std::string_view msg, U primary = 0,
		   std::initializer_list<attr_in> extra = {});
	void error(code c, key msg, std::initializer_list<attr_in> extra);
	void error(code c, std::string_view msg,
		   std::initializer_list<attr_in> extra);

	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void warning(key msg, U primary = 0,
		     std::initializer_list<attr_in> extra = {});
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void warning(std::string_view msg, U primary = 0,
		     std::initializer_list<attr_in> extra = {});
	void warning(key msg, std::initializer_list<attr_in> extra);
	void warning(std::string_view msg, std::initializer_list<attr_in> extra);
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void warning(code c, key msg, U primary = 0,
	     std::initializer_list<attr_in> extra = {});
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void warning(code c, std::string_view msg, U primary = 0,
	     std::initializer_list<attr_in> extra = {});
	void warning(code c, key msg, std::initializer_list<attr_in> extra);
	void warning(code c, std::string_view msg,
	     std::initializer_list<attr_in> extra);

	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void info(key msg, U primary = 0,
		  std::initializer_list<attr_in> extra = {});
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void info(std::string_view msg, U primary = 0,
		  std::initializer_list<attr_in> extra = {});
	void info(key msg, std::initializer_list<attr_in> extra);
	void info(std::string_view msg, std::initializer_list<attr_in> extra);
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void info(code c, key msg, U primary = 0,
	    std::initializer_list<attr_in> extra = {});
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void info(code c, std::string_view msg, U primary = 0,
	    std::initializer_list<attr_in> extra = {});
	void info(code c, key msg, std::initializer_list<attr_in> extra);
	void info(code c, std::string_view msg,
	    std::initializer_list<attr_in> extra);

	/// Appends the nodes of @p other. A report that appends itself, also as
	/// an rvalue, keeps its nodes and adds a copy of them.
	void append(const report& other);
	void append(report&& other);

	/// True when the report holds no node and no recorded out_of_memory,
	/// so it has nothing to print or to append.
	[[nodiscard]] bool empty() const noexcept;
	/// True when the report holds an error node.
	[[nodiscard]] bool has_error() const;
	/// True when the report holds a warning node.
	[[nodiscard]] bool has_warning() const;

	/// The integer value of the first attribute @p k on an error node, or
	/// nullopt when no error node has it. A text, a double or a u64 attr
	/// gives no value.
	[[nodiscard]] std::optional<int64_t> error_attr(key k) const;
	/// The text of the first attribute @p k of kind text on an error node,
	/// or nullopt when no error node has one. The view is valid while the
	/// report does not change.
	[[nodiscard]] std::optional<std::string_view> error_text_attr(key k)
		const;
	/// The integer value of the first attribute @p k of the node
	/// nodes()[@p node_index], read as @ref error_attr does, or nullopt
	/// when the node has none or the index is out of range.
	[[nodiscard]] std::optional<int64_t> num_attr(size_t node_index, key k)
		const;
	/// The text of the first text attribute @p k of nodes()[@p node_index],
	/// or nullopt when the node has none or the index is out of range. The
	/// view is valid while the report does not change.
	[[nodiscard]] std::optional<std::string_view> text_attr(
		size_t node_index, key k) const;

	/// The index in @c nodes() of the first error node, or nullopt when
	/// no node is an error. @c format_message gives the message
	/// with the attributes of the node.
	[[nodiscard]] std::optional<size_t> first_error_index() const;
	/// The message of the first error node in the order of @c nodes(),
	/// or "" when no node is an error.
	[[nodiscard]] std::string_view first_error_message() const;
	/// The code of the first error node, or code::out_of_memory after
	/// @ref set_out_of_memory, or code::unknown.
	[[nodiscard]] code first_error_code() const;

	/// Records a failed allocation with no allocation of its own, for a
	/// report that cannot add a node. @ref has_error() is then true, and a
	/// print writes the label of code::out_of_memory after the nodes.
	void set_out_of_memory() noexcept;
	/// True after @ref set_out_of_memory, also through an append.
	[[nodiscard]] bool out_of_memory() const noexcept;

	/// Rewrite each error node, also a recorded out_of_memory, to a
	/// @ref code::warning node with the same message and attrs, and clear
	/// @ref has_error(), so a recovery keeps the failure history visible.
	void demote_errors_to_warnings();

	std::string format_message(size_t node_idx) const;

	/// Format a microsecond count with the diagnostics time scale
	/// (µs / ms / s), matching how timed scopes are printed.
	static std::string format_time(int64_t micros);

	/// Single pre-order walk over the tree. Errors and warnings emit
	/// flat at indent 0; info-band nodes (info, info_micros,
	/// info_count, info_kb) emit tab-indented per tree depth. Each
	/// line goes to the corresponding sink; empty sinks drop their
	/// lines silently.
	/// Render through @p tc, so a caller wanting plain text (a language
	/// binding filling structured fields, a log file) passes a disabled
	/// term::colors rather than mutating the global one.
	void print(const sinks&, const term::colors& tc = TC) const;
	/// Render each band through its own color set of @p tc.
	void print(const sinks&, const sink_colors& tc) const;
	/// Route all bands to @p os.
	void print(std::ostream& os, const term::colors& tc = TC) const;
	/// Route all bands to @p s.
	void print(const sink& s, const term::colors& tc = TC) const;
	/// Default routing: errors/warnings → std::cerr, info → std::cout.
	void print() const;

	/// Print the error and warning nodes that no print wrote yet, in
	/// pre-order and flat at indent 0, and mark them. A later @ref print
	/// skips them. Info nodes are not printed. Open scopes are allowed.
	void print_pending(const sinks&, const term::colors& tc = TC) const;
	/// Route both bands to @p os.
	void print_pending(std::ostream& os, const term::colors& tc = TC) const;
	/// Route both bands to @p s.
	void print_pending(const sink& s, const term::colors& tc = TC) const;
	/// Default routing: errors/warnings → std::cerr.
	void print_pending() const;

	/// Print every node again like @ref print, also the nodes that a
	/// print already wrote, and mark the error and warning nodes.
	void reprint(const sinks&, const term::colors& tc = TC) const;
	/// Route all bands to @p os.
	void reprint(std::ostream& os, const term::colors& tc = TC) const;
	/// Route all bands to @p s.
	void reprint(const sink& s, const term::colors& tc = TC) const;
	/// Default routing: errors/warnings → std::cerr, info → std::cout.
	void reprint() const;
	[[nodiscard]] const std::vector<node>& nodes() const;
	[[nodiscard]] const std::vector<attr>& attrs() const;

	/// Write @p v as the value of the node at @p idx (no-op if @p idx is
	/// out of range). Used by @ref scope_guard to record elapsed time on
	/// close.
	void set_node_value(int32_t idx, int64_t v);

	/// Append a node under the current parent and open it as the current
	/// parent, with an exact tag, key, value and attributes. @ref pop_node
	/// closes it.
	void push_node(code tag, key name, int64_t value,
		const std::vector<attr_in>& extra = {});
	/// Close the node opened by the last @ref push_node.
	void pop_node();

private:
	std::vector<node> nodes_;
	std::vector<attr> attrs_;
	std::vector<std::string> dyn_strings_;
	// The move of an unordered_map allocates on MSVC, so the map sits
	// behind a pointer and the noexcept move of a result never allocates.
	class string_index {
	public:
		using map_type = std::unordered_map<std::string, int_t>;
		string_index() = default;
		string_index(const string_index& o)
			: map_(o.map_ ? std::make_unique<map_type>(*o.map_) : nullptr) {}
		string_index& operator=(const string_index& o) {
			if (this != &o) {
				map_.reset();
				if (o.map_) map_ = std::make_unique<map_type>(*o.map_);
			}
			return *this;
		}
		string_index(string_index&&) noexcept = default;
		string_index& operator=(string_index&&) noexcept = default;
		explicit operator bool() const noexcept { return bool(map_); }
		void emplace() { map_ = std::make_unique<map_type>(); }
		void reset() noexcept { map_.reset(); }
		map_type* operator->() const noexcept { return map_.get(); }
	private:
		std::unique_ptr<map_type> map_;
	};
	// Side index for intern_dynamic: maps string content → its negative
	// key. Keeps interning O(1); str(key) still indexes into dyn_strings_.
	// Made at its first use, because MSVC allocates an empty unordered_map.
	string_index dyn_strings_index_;
	std::vector<int32_t> scope_stack_;
	// Cache severity presence so both queries take constant time.
	bool has_error_ = false;
	bool has_warning_ = false;
	// a fixed field, so a report records a failed allocation without one
	bool out_of_memory_ = false;
	mutable bool out_of_memory_printed_ = false;

	int32_t current_parent() const;

	/// Push a node of @p tag and make it the current parent. The default
	/// @c info_micros tag (timed) suits @ref scope_guard; @ref parent_guard
	/// uses an explicit tag for non-timed parenting.
	int32_t push_scope(key name,
		code tag = code::info_micros,
		int64_t initial_value = 0);

	/// Drop the top of @c scope_stack_ if it matches @p idx. Pure stack
	/// pop — value updates go through @ref set_node_value.
	void pop_scope(int32_t idx);

	int32_t push_tagged(code tag, key name, int64_t v,
		std::initializer_list<attr_in> extra = {});
	int32_t push_tagged_impl(code tag, key name, int64_t v,
		const attr_in* extra, size_t extra_count);

	// Interns a text attribute at the point it is recorded, so a caller
	// never interns one by hand.
	attr resolve(const attr_in& a);

	// The first attribute @p k of the node, of kind text or else of an
	// integer kind, or nullptr.
	const attr* find_attr(size_t node_index, key k, bool text) const;

	// Shared body for append(const&) and append(&&). The rvalue overload
	// passes an rvalue reference so this template can move dynamic
	// strings instead of copying them.
	template <typename Other>
	void append_impl(Other&& other);

	std::vector<std::vector<size_t>> build_children() const;

	// The widest label of the info rows over every root node.
	size_t max_label_width(
		const std::vector<std::vector<size_t>>& children) const;

	struct value_parts {
		std::string num;
		std::string unit;
	};

	// Number and unit split for column alignment when printing.
	static value_parts format_value_parts(int64_t v, code c);

	// Format a node value with its unit suffix; time auto-scales to
	// µs/ms/s and memory (stored as KB) to kb/mb/gb/tb.
	static std::string format_value(int64_t v, code c);

	// The interned text of a text attr, else the exact number.
	std::string format_attr_value(const attr& a) const;

	struct value_columns {
		size_t num_w  = 0;
		size_t unit_w = 0;
	};

	value_columns value_column_widths() const;

	mutable size_t info_row_ = 0;

	// The walk of print() and reprint(). With @p again a node that a
	// print already wrote prints once more.
	void print_tree(const sinks& s, const sink_colors& tc,
		bool again) const;

	void print_node(const sinks& s,
		const std::vector<std::vector<size_t>>& children, size_t idx,
		size_t level, size_t label_w, value_columns cols,
		const sink_colors& tc, bool again) const;

	// Write the line of a recorded out_of_memory and mark it.
	void print_out_of_memory(const sinks& s, const sink_colors& tc,
		bool again) const;

	// Write the line of the error or warning node @p idx and mark it.
	void print_message(const sinks& s, size_t idx,
		const sink_colors& tc) const;

	std::string color_info_line(const node& n, size_t level,
		size_t label_w, value_columns cols,
		const term::colors& tc) const;
};

std::ostream& operator<<(std::ostream& os, const report& r);

template <typename T> struct result;

/// A result mimics std::expected and additionally carries a unified report
/// (diagnostic messages and metrics) along with the value.
template <typename T>
struct result {
	using value_type        = T;
	using diagnostics_report = struct report;
	using scope_guard       = diagnostics_report::scope_guard;
	/// A @c void result has no value to store, so it holds @c std::monostate
	/// and takes its success state from the absence of an error; the value_
	/// slot then only marks a call to @ref with_value().
	using stored_t = std::conditional_t<std::is_void_v<T>,
		std::monostate, T>;

	template <typename U> friend struct result;

	result() = default;

	/// A result with no value and a report whose root is @p name. A
	/// factory, so a text argument of a constructor is always a value.
	[[nodiscard]] static result named(std::string_view name);

	result(result&& other) noexcept;
	result& operator=(result&& other) noexcept;

	result(const result&)		 = delete;
	result& operator=(const result&) = delete;

	explicit result(stored_t value)
		requires(!std::is_void_v<T>);
	/// A string value from a view or a literal, which std::string takes
	/// only by an explicit conversion.
	template <typename U>
	explicit result(U&& text)
		requires(std::is_same_v<T, std::string>
			&& std::is_convertible_v<U&&, std::string_view>
			&& !std::is_same_v<std::remove_cvref_t<U>, std::string>);
	explicit result(diagnostics_report rep);

	~result();

	/// True when the result holds a value. A @c void result holds one when
	/// its report has no error.
	[[nodiscard]] bool has_value() const;

	stored_t&	 value() &
		requires(!std::is_void_v<T>);
	const stored_t& value() const&
		requires(!std::is_void_v<T>);
	stored_t&&	 value() &&
		requires(!std::is_void_v<T>);

	stored_t& operator*() &
		requires(!std::is_void_v<T> && !std::is_pointer_v<T>);
	const stored_t& operator*() const&
		requires(!std::is_void_v<T> && !std::is_pointer_v<T>);
	stored_t&& operator*() &&
		requires(!std::is_void_v<T> && !std::is_pointer_v<T>);

	stored_t* operator->()
		requires(!std::is_void_v<T> && !std::is_pointer_v<T>);
	const stored_t* operator->() const
		requires(!std::is_void_v<T> && !std::is_pointer_v<T>);

	/// Set the success value in place. If the report already holds an
	/// error, the new value is silently dropped (see
	/// `enforce_error_no_value_invariant`); a DBG-build assertion
	/// catches the misuse.
	stored_t& emplace(stored_t&& v)
		requires(!std::is_void_v<T>);
	template <typename... Args>
	stored_t& emplace(Args&&... args)
		requires(!std::is_void_v<T>);

	/// Same drop-on-error invariant as @ref emplace.
	template <typename U = stored_t>
	result& operator=(U&& v)
		requires(!std::is_void_v<T>);

	/// `operator=`, and it returns the result, so a caller returns in
	/// one statement. The rvalue return admits no further call.
	template <typename U = stored_t>
	[[nodiscard]] result&& with_value(U&& v)
		requires(!std::is_void_v<T>);

	/// @ref with_value, plus a DBG assertion of @ref is_well_formed.
	template <typename U = stored_t>
	[[nodiscard]] result&& with_assert_check_value(U&& v)
		requires(!std::is_void_v<T>);

	/// @ref with_value for a @c void result, which has no value to pass.
	[[nodiscard]] result&& with_value()
		requires(std::is_void_v<T>);

	/// @ref with_assert_check_value for a @c void result.
	[[nodiscard]] result&& with_assert_check_value()
		requires(std::is_void_v<T>);

	void clear_value()
		requires(!std::is_void_v<T>);

	[[nodiscard]] diagnostics_report&      report() &;
	[[nodiscard]] const diagnostics_report& report() const&;
	[[nodiscard]] diagnostics_report&&     report() &&;

	/// Semantic @p code applies to errors only; warnings and infos are
	/// message-only (the top two bits of the `code` tag give the severity).
	/// NOTE: an error on a result that already holds a value will discard
	/// that value (see `enforce_error_no_value_invariant`).
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void error(code c, std::string_view msg, U primary = 0,
		   std::initializer_list<attr_in> extra = {});
	void error(code c, std::string_view msg,
		   std::initializer_list<attr_in> extra);

	/// @ref error, and it returns the result, so a caller returns in one
	/// statement. It discards a held value the same way, and the rvalue
	/// return admits no further call.
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] result&& with_error(code c, std::string_view msg, U primary = 0,
		   std::initializer_list<attr_in> extra = {});
	[[nodiscard]] result&& with_error(code c, std::string_view msg,
		   std::initializer_list<attr_in> extra);

	/// @ref with_error using @ref code_name "code_name(c)" as the message.
	[[nodiscard]] result&& with_error(code c);

	/// @ref with_error, plus a DBG assertion of @ref is_well_formed.
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] result&& with_assert_check_error(code c, std::string_view msg, U primary = 0,
		   std::initializer_list<attr_in> extra = {});
	[[nodiscard]] result&& with_assert_check_error(code c, std::string_view msg,
		   std::initializer_list<attr_in> extra);

	/// @ref with_assert_check_error using @ref code_name "code_name(c)" as the message.
	[[nodiscard]] result&& with_assert_check_error(code c);

	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void warning(std::string_view msg, U primary = 0,
		     std::initializer_list<attr_in> extra = {});
	void warning(std::string_view msg, std::initializer_list<attr_in> extra);
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	void info(std::string_view msg, U primary = 0,
		  std::initializer_list<attr_in> extra = {});
	void info(std::string_view msg, std::initializer_list<attr_in> extra);

	[[nodiscard]] bool has_error() const;

	/// Print the report to @p os, or to sinks. With no argument, errors and
	/// warnings go to @c std::cerr and info to @c std::cout. An empty report
	/// prints nothing.
	void print(std::ostream& os) const;
	void print(const sink& s) const;
	void print(const sinks& s) const;
	void print() const;

	/// Forward to @ref report::print_pending of the report.
	void print_pending(std::ostream& os) const;
	void print_pending(const sink& s) const;
	void print_pending(const sinks& s) const;
	void print_pending() const;

	/// Forward to @ref report::reprint of the report.
	void reprint(std::ostream& os) const;
	void reprint(const sink& s) const;
	void reprint(const sinks& s) const;
	void reprint() const;

	/// @ref print then return @ref has_value(). Default routing:
	/// errors/warnings → @c std::cerr, info → @c std::cout.
	[[nodiscard]] bool print_and_ok() const;
	[[nodiscard]] bool print_and_ok(std::ostream& os) const;
	[[nodiscard]] bool print_and_ok(const sink& s) const;
	[[nodiscard]] bool print_and_ok(const sinks& s) const;

	/// True when the result holds a value or its report holds an error.
	[[nodiscard]] bool is_well_formed() const;

	/// Open a parent scope on this result's report. Tag-driven: info_micros
	/// auto-times; other tags use @p value as the final node value.
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] scope_guard open(report::key name,
		code tag = code::info_micros, U value = 0);
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] scope_guard open(std::string_view name,
		code tag = code::info_micros, U value = 0);
	/// Like @ref open but conditional. Returns a no-op guard when `enable` is `false`.
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] scope_guard open_if(bool enable,
		report::key name,
		code tag = code::info_micros, U value = 0);
	template <typename U = int>
		requires std::is_integral_v<U> || std::is_enum_v<U>
	[[nodiscard]] scope_guard open_if(bool enable,
		std::string_view name,
		code tag = code::info_micros, U value = 0);

	/// Convenience wrapper: open_if(enable, name) + run @p f + return its
	/// result. Mirrors @ref report::step.
	template <typename F>
	auto step(bool enable, report::key name, F&& f) -> decltype(f());
	template <typename F>
	auto step(bool enable, std::string_view name, F&& f) -> decltype(f());

	/// Sugar for @c step(true, name, f).
	template <typename F>
	auto measure(report::key name, F&& f) -> decltype(f());
	template <typename F>
	auto measure(std::string_view name, F&& f) -> decltype(f());

	void append(diagnostics_report&& child);

	/// Merge a child @ref result's report into this one. The child's value
	/// is dropped;
	/// use the underlying primitives if you need it. Attaches the child's
	/// subtree under whichever scope is currently open on this result.
	template <typename U>
	result& merge(result<U>&& child);

	/// Stream-style shorthand for @ref merge. Returns @c *this so multiple
	/// merges can be chained: `r << child_a << child_b;`.
	template <typename U>
	result& operator<<(result<U>&& child);

	/// Merge a void child and report its outcome: true when the child held
	/// no error. The void counterpart of @ref merge_take, which cannot
	/// return @c std::optional<void>. The child's report is merged either
	/// way, so a caller writes `if (!r.merge_ok(expr)) return r;`.
	[[nodiscard]] bool merge_ok(result<void>&& child);

	/// Take @p child's value (if any), merge its report, return the value.
	template <typename U>
	[[nodiscard]] std::optional<U> merge_take(result<U>&& child)
		requires(!std::is_void_v<U>);

	/// Like @ref merge_take, but synthesizes @p c / @p msg on this result
	/// when @p child is malformed (neither value nor error) after the
	/// merge — the ordinary error/value cases pass through unchanged.
	template <typename U>
	[[nodiscard]] std::optional<U> take_or_error(result<U>&& child,
		code c, std::string_view msg)
		requires(!std::is_void_v<U>);

	/// @ref take_or_error, with @p extra attrs attached to the synthesized
	/// error.
	template <typename U>
	[[nodiscard]] std::optional<U> take_or_error(result<U>&& child,
		code c, std::string_view msg,
		std::initializer_list<attr_in> extra)
		requires(!std::is_void_v<U>);

	/// Chain a fallible step. On value, calls @p f with the moved value and
	/// returns its @ref result\<U\>, this result's report merged in before
	/// the child's so message order stays this-then-child. On error,
	/// @p f is not called; returns a @ref result\<U\> carrying the moved
	/// report. F: T -> result\<U\>.
	template <typename F>
	[[nodiscard]] auto and_then(F&& f) &&
		-> std::invoke_result_t<F, stored_t&&>
		requires(!std::is_void_v<T>);

	/// Chain an infallible transform. On value, wraps @c f(value) in a
	/// @ref result\<U\> together with the moved report; a null pointer @c U
	/// remains a legitimate value. On error,
	/// @p f is not called; returns a @ref result\<U\> carrying the moved
	/// report. F: T -> U.
	template <typename F>
	[[nodiscard]] auto transform(F&& f) &&
		-> result<std::invoke_result_t<F, stored_t&&>>
		requires(!std::is_void_v<T>);

	/// Recover from an error. On value, returns this result unchanged and
	/// @p f is not called. On error, calls @p f with this result's report
	/// and returns its alternative @ref result<T>, this result's report
	/// merged in before the alternative's. When @p f succeeds, this
	/// result's error nodes are demoted to warnings first, so the merged
	/// report keeps the failure history without leaving the recovered
	/// result in a has_value() && has_error() state; a failed @p f leaves
	/// the report as is and the chain stays failed.
	/// F: const diagnostics_report& -> result<T>.
	template <typename F>
	[[nodiscard]] result<T> or_else(F&& f) &&;

	/// The value, or @p fallback on error. The report is dropped by this
	/// call by design; read it beforehand if it is still needed.
	[[nodiscard]] stored_t value_or(stored_t fallback) &&
		requires(!std::is_void_v<T>);

private:
	/// Merge this result's report before @p r's, then hand @p r back
	/// carrying the combined report. Shared by and_then/transform/or_else.
	template <typename U>
	result<U> carry_report(result<U>&& r);

	void enforce_error_no_value_invariant();

	std::optional<stored_t> value_ {};
	diagnostics_report diag_rep_ {};
};

template <typename T>
[[nodiscard]] result<T> fail(struct report rep);

template <typename T, typename U = int>
	requires std::is_integral_v<U> || std::is_enum_v<U>
[[nodiscard]] result<T> error(code c, std::string_view msg, U primary = 0,
			      std::initializer_list<attr_in> extra = {});

/// Forward @p src's diagnostic report into a new @ref result whose value
/// is @p value on success, absent on failure. The value/error invariant
/// (`result::enforce_error_no_value_invariant`) still applies, so when
/// @p src carries an error @p value is dropped.
template <typename T, typename U>
[[nodiscard]] result<T> forward_as(result<U>&& src, T value);

/// Print messages (if any) then return the value or @c std::exit @p exit_code.
/// All three bands (errors, warnings, info) are routed to @p os — which
/// defaults to @c std::cerr, so info lines also land on stderr during the
/// exit path. Pass @c std::cout if you need normal info routing.
template <typename T>
T exit_on_fail(result<T>&& r,
	int exit_code = 1,
	std::ostream& os = std::cerr);

/// Runs @p fn, which returns a result<T>, and gives its result. No
/// exception leaves this call. docs/diagnostics.md gives the error of each
/// thrown value, a build with no exceptions, and the Emscripten flags.
template <typename T, typename F>
[[nodiscard]] result<T> guarded(F&& fn, code c,
	std::string_view message) noexcept;

} // namespace idni::diagnostics

#include "diagnostics.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__DIAGNOSTICS_H__
