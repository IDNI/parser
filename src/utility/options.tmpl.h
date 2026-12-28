// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__OPTIONS_TMPL_H__
#define __IDNI__PARSER__UTILITY__OPTIONS_TMPL_H__

#include <algorithm>
#include <cassert>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <system_error>
#include <type_traits>
#include <utility>

#include "../parser_strings.h"
#include "environment.h"

namespace idni {

namespace detail {

template <typename T>
constexpr bool is_option_type_v = std::is_same_v<T, bool>
	|| std::is_same_v<T, std::size_t> || std::is_same_v<T, std::string>
	|| std::is_same_v<T, option_list>;

// set() takes a literal or an int too, so a caller needs no cast.
template <typename T, typename D = std::decay_t<T>>
using option_store_t = std::conditional_t<std::is_same_v<D, bool>, bool,
	std::conditional_t<std::is_integral_v<D>, std::size_t,
	std::conditional_t<std::is_convertible_v<const D&, std::string_view>,
		std::string, D>>>;

template <typename T>
option_value to_option_value(T&& v) {
	using D = std::decay_t<T>;
	using S = option_store_t<T>;
	static_assert(is_option_type_v<S>,
		"an option value is bool, size_t, string or option_list");
	if constexpr (std::is_integral_v<D> && !std::is_same_v<D, bool>) {
		if constexpr (std::is_signed_v<D>) { DBG(assert(v >= 0);) }
		return option_value(static_cast<std::size_t>(v));
	} else return option_value(S(std::forward<T>(v)));
}

/// The text form of @p v, which parse_value() reads back.
TAU_PARSER_LIB_INLINE diagnostics::result<std::string> format_option_value(
	const option_value& v);

TAU_PARSER_LIB_INLINE std::string option_env_name(std::string_view prefix,
	std::string_view name);

// A numeric argument such as -5 is a value, not a short option.
TAU_PARSER_LIB_INLINE bool starts_with_int(std::string_view s);

/// `<scheme>://<rest>`, or `<host>:<port>` with a numeric port.
TAU_PARSER_LIB_INLINE bool is_url(std::string_view s);

TAU_PARSER_LIB_INLINE bool is_option_prefix(std::string_view s);

/// Strip the dashes of @p opt. False when it is no option.
TAU_PARSER_LIB_INLINE bool option_prefix(std::string& opt, bool& is_short);

/// The declarations. A declare() replaces the catalog as a whole.
struct options_catalog {
	std::vector<option_spec> specs;
	std::map<std::string, std::size_t, std::less<>> index;
	std::vector<command_spec> commands;

	std::optional<std::size_t> find(std::string_view name) const {
		auto it = index.find(name);
		if (it == index.end()) return std::nullopt;
		return it->second;
	}
	const command_spec* command(std::string_view name) const {
		for (const auto& c : commands) if (c.name == name) return &c;
		return nullptr;
	}
};

// The surfaces are left out: a tool adds them after a library declared
// the option, and the library may declare the option again.
TAU_PARSER_LIB_INLINE bool same_spec_without_surfaces(const option_spec& a,
	const option_spec& b);

// A raw text keeps its bytes: no quotes, no escapes, no trim.
TAU_PARSER_LIB_INLINE bool reads_raw(const option_spec& o);

TAU_PARSER_LIB_INLINE diagnostics::result<option_value> parse_value(
	const option_spec& o, std::string_view text);

TAU_PARSER_LIB_INLINE std::optional<option_value> read_value(
	const option_spec& o, std::string_view text, diagnostics::report& rep);

/// Report in @p r when @p sf does not fit the option @p o of @p cat: a
/// default of another kind, a default on the global surface, or a short
/// letter that another option uses on the same command.
TAU_PARSER_LIB_INLINE void check_surface(const options_catalog& cat,
	const option_spec& o, const option_surface& sf,
	diagnostics::result<void>& r);

template <typename T>
T typed(const option_value& v) {
	if (const T* p = std::get_if<T>(&v)) return *p;
	DBG(assert(false && "an option is read with another type");)
	return T{};
}

// null until the first options() call or scope of the thread
TAU_PARSER_LIB_INLINE options_repository*& current_options();

} // namespace detail

template <typename T>
T options_repository::get(std::string_view name) const {
	static_assert(detail::is_option_type_v<T>,
		"an option value is bool, size_t, string or option_list");
	const auto i = cat_->find(name);
	if (!i) {
		DBG(assert(false && "an unknown option is read");)
		return T{};
	}
	return detail::typed<T>(effective(*i));
}

template <typename T>
void options_repository::set(std::string_view name, T value) {
	option_value v = detail::to_option_value(std::move(value));
	const auto i = cat_->find(name);
	if (!i) {
		DBG(assert(false && "an unknown option is set");)
		return;
	}
	if (cat_->specs[*i].fallback.index() != v.index()) {
		DBG(assert(false && "an option is set with another type");)
		return;
	}
	// a typed write comes from the program, so a codec error is a bug
	auto r = store(*i, std::move(v));
	DBG(assert(!r.has_error() && "a typed write does not fit the field");)
}

template <typename T>
diagnostics::result<void> options_repository::bind(std::string_view name,
	T& field, option_hook after)
{
	static_assert(detail::is_option_type_v<T>,
		"a field without a codec has the type of its option");
	T* f = &field;
	return bind_at(name, detail::option_binding{
		[f] { return option_value(*f); },
		[f](const option_value& v, bool assign) {
			diagnostics::result<void> r;
			const T* x = std::get_if<T>(&v);
			DBG(assert(x
				&& "a bound option is written with another type");)
			if (x && assign) *f = *x;
			return r;
		},
		std::move(after) });
}

template <typename T, typename Codec>
	requires option_codec<Codec, T>
diagnostics::result<void> options_repository::bind(std::string_view name,
	T& field, Codec codec, option_hook after)
{
	T* f = &field;
	return bind_at(name, detail::option_binding{
		[f, codec] { return option_value(codec.to_value(*f)); },
		[f, codec](const option_value& v, bool assign) {
			diagnostics::result<void> r;
			auto x = r.merge_take(codec.from_value(v));
			if (x && assign) *f = std::move(*x);
			return r;
		},
		std::move(after) });
}

} // namespace idni

#ifdef TAU_PARSER_BUILD_HEADER_ONLY
#include "options.impl.h"
#endif

#endif // __IDNI__PARSER__UTILITY__OPTIONS_TMPL_H__
