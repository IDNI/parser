// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__NET__LINE_CHALLENGE_TEST_H__
#define __IDNI__PARSER__TESTS__NET__LINE_CHALLENGE_TEST_H__

// The made-up proof of the challenge tests. Include it after doctest.

#include <array>
#include <span>
#include <string>
#include <string_view>

#include <openssl/digest.h>
#include <openssl/hmac.h>

#include "format/json/json.h"
#include "utility/hex.h"

namespace line_challenge_test {

using namespace idni;
using jt = format::json::tree;

// A made-up key of the test program. The proof is the HMAC-SHA256 of the
// nonce under it, as hex.
inline constexpr std::string_view challenge_key = "made-up test key";

// The server thread calls it too, so a failed HMAC gives "", which no
// check accepts, and no doctest macro throws there.
inline std::string test_proof(std::string_view nonce) {
	std::array<unsigned char, EVP_MAX_MD_SIZE> mac{};
	unsigned len = 0;
	if (HMAC(EVP_sha256(), challenge_key.data(), challenge_key.size(),
			reinterpret_cast<const unsigned char*>(nonce.data()),
			nonce.size(), mac.data(), &len) == nullptr)
		return {};
	std::string out;
	append_hex(out, std::as_bytes(std::span(mac.data(), len)));
	return out;
}

// The nonce of the challenge line @p line, or "" when it is no challenge.
inline std::string nonce_of(const std::string& line) {
	auto v = jt::get(std::string_view(line));
	if (!v.has_value()) return {};
	const std::string* n = format::json::string_member(v.value(),
		"challenge");
	if (!n || n->size() != 64 || line != "{\"challenge\":\"" + *n + "\"}"
			|| n->find_first_not_of("0123456789abcdef")
				!= std::string::npos)
		return {};
	return *n;
}

// The answer_challenge of a client with the made-up key.
inline diagnostics::result<htref> answer_proof(std::string_view nonce) {
	diagnostics::result<htref> r;
	return r.with_value(jt::geth(jt::build_object({ jt::build_pair("proof",
		jt::build_string(test_proof(nonce))) })));
}

} // namespace line_challenge_test

#endif // __IDNI__PARSER__TESTS__NET__LINE_CHALLENGE_TEST_H__
