// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__TEST_ENV_H__
#define __IDNI__PARSER__TESTS__TEST_ENV_H__

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "utility/win_args.h"
#else
#include <cstdlib>
#endif

// Windows sets the Win32 block, which env_value reads and which keeps an
// empty value. A UTF-8 value becomes UTF-16 as in env_value.
inline void test_setenv(const char* name, const char* value) {
#ifdef _WIN32
	::SetEnvironmentVariableW(idni::win_widen(name).c_str(),
		idni::win_widen(value).c_str());
#else
	setenv(name, value, 1);
#endif
}

inline void test_unsetenv(const char* name) {
#ifdef _WIN32
	// a null value removes the variable
	::SetEnvironmentVariableW(idni::win_widen(name).c_str(), nullptr);
#else
	unsetenv(name);
#endif
}

#endif // __IDNI__PARSER__TESTS__TEST_ENV_H__
