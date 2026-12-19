// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "net/tls_trust.h"
#include "saved_env.h"

#include <boost/asio/ssl/context.hpp>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
// wincrypt.h defines X509_NAME as a store id. The TLS headers came first
// through Boost.Asio, so they cannot undefine it here.
#undef X509_NAME
#endif

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef _WIN32
#include <direct.h>
#endif

#include "parser_strings.h"
#include "utility/environment.h"
#include "utility/filesystem.h"

using namespace idni;

namespace {

std::string scratch_path(const char* name) {
	return (std::string(PROJECT_BINARY_DIR) + "/" + name);
}

std::string scratch_dir(const char* prefix) {
#ifdef _WIN32
	char buf[MAX_PATH] = {};
	::GetTempPathA(MAX_PATH, buf);
	std::string base(buf);
	for (auto& c : base) if (c == '\\') c = '/';
	std::string path = base + prefix
		+ std::to_string(::GetCurrentProcessId());
	::_mkdir(path.c_str());
	return path;
#else
	std::string tmpl = std::string(PROJECT_BINARY_DIR) + "/" + prefix
		+ "XXXXXX";
	REQUIRE(::mkdtemp(tmpl.data()) != nullptr);
	return tmpl;
#endif
}

// A self-signed certificate made with the X509 API.
X509* make_cert() {
	EVP_PKEY* key = EVP_RSA_gen(2048);
	REQUIRE(key != nullptr);
	X509* x = X509_new();
	REQUIRE(x != nullptr);
	REQUIRE(X509_set_version(x, 2) == 1);
	REQUIRE(ASN1_INTEGER_set(X509_get_serialNumber(x), 1) == 1);
	REQUIRE(X509_gmtime_adj(X509_get_notBefore(x), 0) != nullptr);
	REQUIRE(X509_gmtime_adj(X509_get_notAfter(x), 60 * 60 * 24 * 365)
		!= nullptr);
	REQUIRE(X509_set_pubkey(x, key) == 1);
	X509_NAME* name = X509_get_subject_name(x);
	REQUIRE(X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
		reinterpret_cast<const unsigned char*>("tls_trust_test"),
		-1, -1, 0) == 1);
	REQUIRE(X509_set_issuer_name(x, name) == 1);
	REQUIRE(X509_sign(x, key, EVP_sha256()) > 0);
	EVP_PKEY_free(key);
	return x;
}

void write_pem(const std::string& path, X509* x) {
	FILE* f = std::fopen(path.c_str(), "w");
	REQUIRE(f != nullptr);
	REQUIRE(PEM_write_X509(f, x) == 1);
	std::fclose(f);
}

int store_count(boost::asio::ssl::context& ctx) {
	STACK_OF(X509_OBJECT)* objects =
		X509_STORE_get1_objects(SSL_CTX_get_cert_store(ctx.native_handle()));
	REQUIRE(objects != nullptr);
	const int n = static_cast<int>(sk_X509_OBJECT_num(objects));
	sk_X509_OBJECT_pop_free(objects, X509_OBJECT_free);
	return n;
}

void remove_dir(const std::string& dir) {
	std::error_code ec;
	std::filesystem::remove_all(std::filesystem::path(dir), ec);
}

} // namespace

TEST_CASE("a CA file made with the X509 API fills the store") {
	const std::string path = scratch_path("tls_trust_cert.pem");
	X509* x = make_cert();
	write_pem(path, x);
	X509_free(x);

	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, path);
	REQUIRE(r.has_value());
	CHECK(store_count(ctx) == 1);
	std::remove(path.c_str());
}

TEST_CASE("a missing CA file is an error") {
	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx,
		"/nonexistent/tls_trust_missing.pem");
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_message()
		== parser_strings::messages::cannot_open_file);
}

TEST_CASE("a file with no certificate is an error") {
	const std::string path = scratch_path("tls_trust_nocert.pem");
	{
		FILE* f = std::fopen(path.c_str(), "w");
		REQUIRE(f != nullptr);
		std::fputs("no certificate here\n", f);
		std::fclose(f);
	}
	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, path);
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_message()
		== parser_strings::messages::net_bad_ca_file);
	std::remove(path.c_str());
}

TEST_CASE("SSL_CERT_FILE with a good PEM fills the store") {
	const std::string path = scratch_path("tls_trust_env_file.pem");
	X509* x = make_cert();
	write_pem(path, x);
	X509_free(x);
	saved_env guard("SSL_CERT_FILE");
	test_setenv("SSL_CERT_FILE", path.c_str());

	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, "");
	REQUIRE(r.has_value());
	CHECK(store_count(ctx) == 1);
	std::remove(path.c_str());
}

TEST_CASE("SSL_CERT_FILE with a missing path is an error") {
	saved_env guard("SSL_CERT_FILE");
	test_setenv("SSL_CERT_FILE", "/nonexistent/tls_trust_env_missing.pem");

	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, "");
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_message()
		== parser_strings::messages::cannot_open_file);
}

TEST_CASE("SSL_CERT_DIR with a good directory fills the store") {
	const std::string dir = scratch_dir("tls_trust_capath_");
	X509* x = make_cert();
	unsigned long h = X509_subject_name_hash(x);
	char name[16];
	std::snprintf(name, sizeof(name), "%08lx.0", h);
	write_pem(dir + "/" + name, x);
	X509_free(x);
	saved_env file_guard("SSL_CERT_FILE");
	saved_env guard("SSL_CERT_DIR");
	test_unsetenv("SSL_CERT_FILE");
	test_setenv("SSL_CERT_DIR", dir.c_str());

	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, "");
	CHECK(r.has_value());
	remove_dir(dir);
}

TEST_CASE("SSL_CERT_DIR with a file is an error") {
	const std::string path = scratch_path("tls_trust_env_dir_file.pem");
	X509* x = make_cert();
	write_pem(path, x);
	X509_free(x);
	saved_env file_guard("SSL_CERT_FILE");
	saved_env guard("SSL_CERT_DIR");
	test_unsetenv("SSL_CERT_FILE");
	test_setenv("SSL_CERT_DIR", path.c_str());

	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, "");
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_message()
		== parser_strings::messages::net_bad_ca_file);
	std::remove(path.c_str());
}

TEST_CASE("SSL_CERT_FILE comes before SSL_CERT_DIR") {
	saved_env file_guard("SSL_CERT_FILE");
	saved_env guard("SSL_CERT_DIR");
	test_setenv("SSL_CERT_FILE", "/nonexistent/tls_trust_env_first.pem");
	test_setenv("SSL_CERT_DIR", PROJECT_BINARY_DIR);

	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, "");
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_message()
		== parser_strings::messages::cannot_open_file);
}

TEST_CASE("SSL_CERT_DIR with a missing path is an error") {
	saved_env file_guard("SSL_CERT_FILE");
	saved_env guard("SSL_CERT_DIR");
	test_unsetenv("SSL_CERT_FILE");
	test_setenv("SSL_CERT_DIR", "/nonexistent/tls_trust_env_dir");

	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, "");
	REQUIRE_FALSE(r.has_value());
	CHECK(r.report().first_error_message()
		== parser_strings::messages::cannot_open_file);
}

TEST_CASE("an empty CA file loads the system store") {
	const char* known[] = {
		"/etc/ssl/certs/ca-certificates.crt",
		"/etc/pki/tls/certs/ca-bundle.crt",
		"/etc/ssl/cert.pem",
		"/etc/ssl/ca-bundle.pem",
	};
	bool any = false;
	for (const char* p : known)
		if (fs::exists(fs::to_path(p))) { any = true; break; }
	saved_env file_guard("SSL_CERT_FILE");
	saved_env dir_guard("SSL_CERT_DIR");
	test_unsetenv("SSL_CERT_FILE");
	test_unsetenv("SSL_CERT_DIR");
	if (!any) {
		auto fe = env_value("SSL_CERT_FILE");
		auto de = env_value("SSL_CERT_DIR");
		REQUIRE(fe.has_value());
		REQUIRE(de.has_value());
		if ((!fe.value() || fe.value()->empty())
				&& (!de.value() || de.value()->empty())) {
			MESSAGE("no system CA file on this machine, skipping");
			return;
		}
	}
	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, "");
	REQUIRE(r.has_value());
	CHECK(store_count(ctx) >= 1);
	CHECK(ERR_peek_error() == 0);
}

#ifdef _WIN32
TEST_CASE("with both variables unset the store holds the Windows roots") {
	HCERTSTORE root = CertOpenSystemStoreW(0, L"ROOT");
	REQUIRE(root != nullptr);
	// The store skips a certificate that it cannot read, and it keeps one copy
	// of a certificate that the ROOT store holds twice.
	int roots = 0;
	const CERT_CONTEXT* cert = nullptr;
	while ((cert = CertEnumCertificatesInStore(root, cert)) != nullptr) {
		const unsigned char* p = cert->pbCertEncoded;
		X509* x = d2i_X509(nullptr, &p, static_cast<long>(cert->cbCertEncoded));
		if (!x) continue;
		X509_free(x);
		++roots;
	}
	CertCloseStore(root, 0);
	REQUIRE(roots > 0);
	saved_env file_guard("SSL_CERT_FILE");
	saved_env dir_guard("SSL_CERT_DIR");
	test_unsetenv("SSL_CERT_FILE");
	test_unsetenv("SSL_CERT_DIR");

	boost::asio::ssl::context ctx(boost::asio::ssl::context::tlsv12_client);
	auto r = load_trust_store(ctx, "");
	REQUIRE(r.has_value());
	CHECK(store_count(ctx) >= 1);
	CHECK(store_count(ctx) <= roots);
	CHECK(ERR_peek_error() == 0);
}
#endif
