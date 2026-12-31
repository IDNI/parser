// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "hmac.h"

#include <openssl/digest.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>

#include "parser_strings.h"

namespace idni {

diagnostics::result<secret_bytes> hmac_sha256(std::span<const std::byte> key,
	std::span<const std::byte> message)
{
	auto r = secret_bytes::zeroed(SHA256_DIGEST_LENGTH);
	if (!r.has_value()) return r;
	if (HMAC(EVP_sha256(), key.data(), key.size(),
			reinterpret_cast<const unsigned char*>(message.data()),
			message.size(),
			reinterpret_cast<unsigned char*>(r->mutable_bytes().data()),
			nullptr) == nullptr)
		return r.with_error(diagnostics::code::internal_error,
			parser_strings::messages::net_hmac_failed);
	return r;
}

} // namespace idni
