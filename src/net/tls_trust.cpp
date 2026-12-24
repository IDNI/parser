// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Boost.Asio includes winsock2.h before windows.h, so the Windows defines
// come first.
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#endif

#include "tls_trust.h"

#include <openssl/err.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>

// Other OpenSSL headers compile, but the BoringSSL link then misses symbols.
#ifndef OPENSSL_IS_BORINGSSL
#error "tauparser_net links BoringSSL, but the compiler found other OpenSSL headers"
#endif

#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#endif

#include "parser_strings.h"
#include "utility/environment.h"
#include "utility/filesystem.h"

namespace idni {

namespace {

using parser_strings::label;
using parser_strings::messages;

// One PEM file into the store. @p tolerate_fail clears a stale TLS library
// error when the caller will try another path.
bool load_file(SSL_CTX* ctx, const char* path, bool tolerate_fail = false) {
	if (SSL_CTX_load_verify_locations(ctx, path, nullptr) == 1) return true;
	if (tolerate_fail) ERR_clear_error();
	return false;
}

bool load_dir(SSL_CTX* ctx, const char* path, bool tolerate_fail = false) {
	if (SSL_CTX_load_verify_locations(ctx, nullptr, path) == 1) return true;
	if (tolerate_fail) ERR_clear_error();
	return false;
}

bool store_has_certs(SSL_CTX* ctx) {
	STACK_OF(X509_OBJECT)* objects =
		X509_STORE_get1_objects(SSL_CTX_get_cert_store(ctx));
	if (!objects) return false;
	const bool any = sk_X509_OBJECT_num(objects) > 0;
	sk_X509_OBJECT_pop_free(objects, X509_OBJECT_free);
	return any;
}

// Known system CA bundles, in the order tried. First existing file wins.
constexpr const char* system_ca_files[] = {
	"/etc/ssl/certs/ca-certificates.crt",  // Debian, Ubuntu, Arch
	"/etc/pki/tls/certs/ca-bundle.crt",     // Red Hat, Fedora, CentOS
	"/etc/ssl/cert.pem",                    // Alpine, macOS
	"/etc/ssl/ca-bundle.pem",               // openSUSE
};

#ifdef _WIN32
// Copy the certificates of the Windows ROOT store into the X509 store of the
// context.
bool load_windows_root(SSL_CTX* ctx) {
	HCERTSTORE store = CertOpenSystemStoreW(0, L"ROOT");
	if (!store) return false;
	X509_STORE* target = SSL_CTX_get_cert_store(ctx);
	size_t count = 0;
	const CERT_CONTEXT* cert = nullptr;
	while ((cert = CertEnumCertificatesInStore(store, cert)) != nullptr) {
		const unsigned char* p = cert->pbCertEncoded;
		X509* x = d2i_X509(nullptr, &p,
			static_cast<long>(cert->cbCertEncoded));
		if (!x) continue;
		X509_STORE_add_cert(target, x);
		X509_free(x);
		++count;
	}
	CertCloseStore(store, 0);
	return count != 0;
}
#endif

} // namespace

diagnostics::result<void> load_trust_store(
	boost::asio::ssl::context& ctx, const std::string& ca_file)
{
	diagnostics::result<void> res;
	SSL_CTX* native = ctx.native_handle();

	auto bad_file = [&res](std::string_view path) {
		res.error(diagnostics::code::io_error,
			messages::net_bad_ca_file, { { label::path, path } });
		return std::move(res);
	};
	auto missing_file = [&res](std::string_view path) {
		res.error(diagnostics::code::io_error,
			messages::cannot_open_file, { { label::path, path } });
		return std::move(res);
	};

	if (!ca_file.empty()) {
		if (!fs::exists(fs::to_path(ca_file)))
			return missing_file(ca_file);
		if (!load_file(native, ca_file.c_str()) || !store_has_certs(native))
			return bad_file(ca_file);
		return res.with_value();
	}

	// The variables come first on every platform, as in the default paths of
	// BoringSSL.
	auto file_opt = res.merge_take(env_value("SSL_CERT_FILE"));
	if (res.report().has_error()) return res;
	if (file_opt && *file_opt && !(*file_opt)->empty()) {
		const std::string& file = **file_opt;
		if (!fs::exists(fs::to_path(file)))
			return missing_file(file);
		if (!load_file(native, file.c_str()) || !store_has_certs(native))
			return bad_file(file);
		return res.with_value();
	}
	auto dir_opt = res.merge_take(env_value("SSL_CERT_DIR"));
	if (res.report().has_error()) return res;
	if (dir_opt && *dir_opt && !(*dir_opt)->empty()) {
		const std::string& dir = **dir_opt;
		if (!fs::exists(fs::to_path(dir)))
			return missing_file(dir);
		// The load only adds a lookup folder, so it takes each path.
		if (!fs::is_directory(fs::to_path(dir)) || !load_dir(native, dir.c_str()))
			return bad_file(dir);
		return res.with_value();
	}
#ifdef _WIN32
	if (load_windows_root(native)) return res.with_value();
#else
	for (const char* file : system_ca_files)
		if (load_file(native, file, true)) return res.with_value();
#endif

	res.error(diagnostics::code::io_error, messages::net_no_trusted_ca);
	return res;
}

} // namespace idni
