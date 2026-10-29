// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_ADDRESS_TMPL_H__
#define __IDNI__PARSER__NET__LINE_ADDRESS_TMPL_H__

#include <cctype>
#include <string>
#include <string_view>
#include <utility>

#include "line_address.h"
#include "parser_strings.h"
#include "../format/iri/iri_ip.h"
#include "../utility/filesystem.h"

namespace idni {

namespace line_address_detail {

inline diagnostics::result<connect_target> bad(
	diagnostics::result<connect_target>& res, std::string_view text)
{
	res.error(diagnostics::code::invalid_argument,
		parser_strings::messages::net_bad_address,
		{ { parser_strings::label::value, std::string(text) } });
	return std::move(res);
}

// "<host>[:<port>]" or "[<ipv6>][:<port>]" into @p t. False on a bad
// form or a missing host. A missing port keeps the port of @p t.
inline bool parse_host_port(std::string_view rest, connect_target& t) {
	// a path, a query, a fragment or user info
	if (rest.empty() || rest.find_first_of("/?#@") != std::string_view::npos)
		return false;
	std::string_view port_text;
	bool has_port = false;
	if (rest.front() == '[') {
		auto close = rest.find(']');
		if (close == std::string_view::npos || close == 1) return false;
		auto host = rest.substr(1, close - 1);
		for (char c : host)
			if (!std::isxdigit(static_cast<unsigned char>(c))
					&& c != ':' && c != '.')
				return false;
		t.host = std::string(host);
		auto after = rest.substr(close + 1);
		if (!after.empty()) {
			if (after.front() != ':') return false;
			port_text = after.substr(1);
			has_port = true;
		}
	} else {
		if (auto colon = rest.rfind(':');
				colon != std::string_view::npos) {
			// an IPv6 address needs its brackets
			if (rest.substr(0, colon).find(':')
					!= std::string_view::npos)
				return false;
			port_text = rest.substr(colon + 1);
			has_port = true;
			rest = rest.substr(0, colon);
		}
		if (rest.empty() || rest.find_first_of("[]")
				!= std::string_view::npos)
			return false;
		for (char ch : rest) {
			const auto c = static_cast<unsigned char>(ch);
			if (c <= 0x20 || c == 0x7f) return false;
		}
		t.host = std::string(rest);
	}
	if (!has_port) return true;
	if (port_text.empty()) return false;
	unsigned long p = 0;
	for (char c : port_text) {
		if (c < '0' || c > '9') return false;
		p = p * 10 + static_cast<unsigned long>(c - '0');
		if (p > 65535) return false;
	}
	if (p == 0) return false;
	t.port = static_cast<uint16_t>(p);
	return true;
}

} // namespace line_address_detail

inline std::string_view kind_name(line_transport_kind k) {
	switch (k) {
	case line_transport_kind::local_socket: return "local_socket";
	case line_transport_kind::tcp: return "tcp";
	case line_transport_kind::websocket: return "websocket";
	}
	return "";
}

inline diagnostics::result<connect_target> parse_connect_address(
	std::string_view text, const connect_address_rules& rules)
{
	using line_address_detail::bad;
	diagnostics::result<connect_target> res;
	connect_target t;
	t.port = rules.default_port;
	auto local = [&res, &t, text](std::string_view path) {
		if (path.empty()) return bad(res, text);
		auto p = res.merge_take(fs::expand_home(path));
		if (!p) return std::move(res);
		t.kind = line_transport_kind::local_socket;
		t.path = std::move(*p);
		return res.with_value(std::move(t));
	};
	if (text.empty()) {
		if (rules.default_socket_path.empty()) return bad(res, text);
		t.kind = line_transport_kind::local_socket;
		t.path = rules.default_socket_path;
		return res.with_value(std::move(t));
	}
	if (text.front() == '/' || text.front() == '~') return local(text);
#ifdef _WIN32
	if (text.starts_with("\\\\")) return local(text);
#endif
	std::string_view rest = text;
	t.kind = line_transport_kind::tcp;
	if (auto sep = rest.find("://"); sep != std::string_view::npos) {
		const auto scheme = rest.substr(0, sep);
		rest.remove_prefix(sep + 3);
		if (scheme == std::string(rules.scheme) + "+unix")
			return local(rest);
		if (scheme == "ws" || scheme == "wss") {
			t.kind = line_transport_kind::websocket;
			t.secure = scheme == "wss";
			if (auto slash = rest.find('/');
					slash != std::string_view::npos) {
				const auto path = rest.substr(slash);
				for (char ch : path) {
					const auto c = static_cast<unsigned char>(ch);
					if (c <= 0x20 || c == 0x7f || c == '#')
						return bad(res, text);
				}
				t.ws_path = std::string(path);
				rest = rest.substr(0, slash);
			}
		} else if (scheme == rules.scheme
				|| scheme == std::string(rules.scheme) + "s") {
			t.secure = scheme.size() != rules.scheme.size();
			if (!rest.empty() && rest.back() == '/') rest.remove_suffix(1);
		} else return bad(res, text);
	}
	if (!line_address_detail::parse_host_port(rest, t)) return bad(res, text);
	return res.with_value(std::move(t));
}

inline bool is_loopback_host(std::string_view host) {
	constexpr std::string_view localhost = "localhost";
	if (host.size() == localhost.size()) {
		bool same = true;
		for (size_t i = 0; i != host.size(); ++i)
			same = same && std::tolower(static_cast<unsigned char>(
				host[i])) == localhost[i];
		if (same) return true;
	}
	// 45 bytes hold the longest IPv6 text, so a longer host needs no parse
	if (host.size() > 45) return false;
	// the IRI parse takes the whole text, so a zone id, trailing text and
	// an embedded NUL byte give no address
	if (auto v4 = format::iri::ipv4_bytes(host); v4.has_value())
		return v4.value()[0] == 127;
	auto v6 = format::iri::ipv6_bytes(host);
	if (!v6.has_value()) return false;
	const auto& b = v6.value();
	auto zero = [&b](size_t from, size_t to) {
		for (size_t i = from; i != to; ++i) if (b[i] != 0) return false;
		return true;
	};
	if (zero(0, 15) && b[15] == 1) return true;
	// an IPv4 address mapped into IPv6, ::ffff:a.b.c.d
	return zero(0, 10) && b[10] == 0xff && b[11] == 0xff && b[12] == 127;
}

inline bool is_loopback(const connect_target& t) {
	return t.kind == line_transport_kind::local_socket
		|| is_loopback_host(t.host);
}

inline diagnostics::result<void> require_tls_for_remote(std::string_view host,
	bool secure, std::string_view message) noexcept
{
	// the IRI parse of the host allocates, so a failed allocation is a
	// report and not an exception
	return diagnostics::guarded<void>([&] {
		diagnostics::result<void> r;
		if (secure || is_loopback_host(host)) return r.with_value();
		return r.with_error(diagnostics::code::invalid_argument, message,
			{ { parser_strings::label::value, host } });
	}, diagnostics::code::internal_error,
		parser_strings::messages::net_tls_check_failed);
}

inline diagnostics::result<void> require_tls_for_remote(
	const connect_target& t, std::string_view message) noexcept
{
	return diagnostics::guarded<void>([&] {
		diagnostics::result<void> r;
		if (t.secure || is_loopback(t)) return r.with_value();
		return r.with_error(diagnostics::code::invalid_argument, message,
			{ { parser_strings::label::value, t.host } });
	}, diagnostics::code::internal_error,
		parser_strings::messages::net_tls_check_failed);
}

} // namespace idni

#endif // __IDNI__PARSER__NET__LINE_ADDRESS_TMPL_H__
