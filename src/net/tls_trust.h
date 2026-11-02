// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__TLS_TRUST_H__
#define __IDNI__PARSER__NET__TLS_TRUST_H__

#include <string>

#include <boost/asio/ssl/context.hpp>

#include "utility/diagnostics.h"

namespace idni {

/// Fill the certificate store of @p ctx with the CA certificates of @p ca_file.
/// Empty reads SSL_CERT_FILE, then SSL_CERT_DIR, then the system store (the
/// ROOT store on Windows) when both are unset or empty. Errors name the cause.
diagnostics::result<void> load_trust_store(
	boost::asio::ssl::context& ctx, const std::string& ca_file);

} // namespace idni

#endif // __IDNI__PARSER__NET__TLS_TRUST_H__
