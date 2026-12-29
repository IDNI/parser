/* The Argon2id tags of RFC 9106 section 5.3 and of kats/argon2id_v16. */

#include <stdio.h>
#include <string.h>

#include <argon2.h>

static const unsigned char rfc9106_tag[32] = {
	0x0d, 0x64, 0x0d, 0xf5, 0x8d, 0x78, 0x76, 0x6c,
	0x08, 0xc0, 0x37, 0xa3, 0x4a, 0x8b, 0x53, 0xc9,
	0xd0, 0x1e, 0xf0, 0x45, 0x2d, 0x75, 0xb6, 0x5e,
	0xb5, 0x25, 0x20, 0xe9, 0x6b, 0x01, 0xe6, 0x59
};

static const unsigned char v16_tag[32] = {
	0xb6, 0x46, 0x15, 0xf0, 0x77, 0x89, 0xb6, 0x6b,
	0x64, 0x5b, 0x67, 0xee, 0x9e, 0xd3, 0xb3, 0x77,
	0xae, 0x35, 0x0b, 0x6b, 0xfc, 0xbb, 0x0f, 0xc9,
	0x51, 0x41, 0xea, 0x8f, 0x32, 0x26, 0x13, 0xc0
};

static int check_tag(const char *name, uint32_t version,
		const unsigned char *expected) {
	unsigned char out[32], pwd[32], salt[16], secret[8], ad[12];
	argon2_context ctx;
	int rc;
	memset(pwd, 0x01, sizeof pwd);
	memset(salt, 0x02, sizeof salt);
	memset(secret, 0x03, sizeof secret);
	memset(ad, 0x04, sizeof ad);
	memset(&ctx, 0, sizeof ctx);
	ctx.out = out;
	ctx.outlen = sizeof out;
	ctx.pwd = pwd;
	ctx.pwdlen = sizeof pwd;
	ctx.salt = salt;
	ctx.saltlen = sizeof salt;
	ctx.secret = secret;
	ctx.secretlen = sizeof secret;
	ctx.ad = ad;
	ctx.adlen = sizeof ad;
	ctx.t_cost = 3;
	ctx.m_cost = 32;
	ctx.lanes = 4;
	ctx.threads = 4;
	ctx.version = version;
	rc = argon2_ctx(&ctx, Argon2_id);
	if (rc != ARGON2_OK) {
		printf("%s: argon2_ctx: %s\n", name, argon2_error_message(rc));
		return 1;
	}
	if (memcmp(out, expected, sizeof out) != 0) {
		printf("%s: the tag differs\n", name);
		return 1;
	}
	printf("%s: OK\n", name);
	return 0;
}

/* The encoded form goes through encoding.c, which the tags do not reach. */
static int check_encoded(void) {
	const char pwd[] = "password", salt[] = "somesalt";
	char encoded[128];
	int rc;
	rc = argon2id_hash_encoded(2, 64, 1, pwd, strlen(pwd), salt, strlen(salt),
		32, encoded, sizeof encoded);
	if (rc != ARGON2_OK) {
		printf("encoded: %s\n", argon2_error_message(rc));
		return 1;
	}
	if (argon2id_verify(encoded, pwd, strlen(pwd)) != ARGON2_OK) {
		printf("encoded: the password does not verify\n");
		return 1;
	}
	if (argon2id_verify(encoded, "passwore", strlen(pwd))
			!= ARGON2_VERIFY_MISMATCH) {
		printf("encoded: another password verifies\n");
		return 1;
	}
	printf("encoded: OK\n");
	return 0;
}

int main(void) {
	int failed = 0;
	failed |= check_tag("RFC 9106 section 5.3", ARGON2_VERSION_13,
		rfc9106_tag);
	failed |= check_tag("kats/argon2id_v16", ARGON2_VERSION_10, v16_tag);
	failed |= check_encoded();
	return failed;
}
