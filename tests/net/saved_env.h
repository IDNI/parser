// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__NET__SAVED_ENV_H__
#define __IDNI__PARSER__TESTS__NET__SAVED_ENV_H__

#include <optional>
#include <string>

#include "quiet_doctest.h"
#include "test_env.h"
#include "utility/environment.h"

// Gives one variable of the environment its old value at the end of a test.
struct saved_env {
	const char* name;
	std::optional<std::string> old;
	explicit saved_env(const char* n) : name(n) {
		auto r = idni::env_value(n);
		REQUIRE(r.has_value());
		if (r.value()) old = *r.value();
	}
	~saved_env() {
		if (old) test_setenv(name, old->c_str());
		else test_unsetenv(name);
	}
};

#endif // __IDNI__PARSER__TESTS__NET__SAVED_ENV_H__
