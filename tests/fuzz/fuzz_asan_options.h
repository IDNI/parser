// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__FUZZ__FUZZ_ASAN_OPTIONS_H__
#define __IDNI__PARSER__TESTS__FUZZ__FUZZ_ASAN_OPTIONS_H__

#include <cstddef>

// The libstdc++ 16 temporary buffer of std::stable_sort with clang 22 frees
// with free() what operator new gave, so only that frame skips the check.
extern "C" const char* __asan_default_suppressions();
extern "C" const char* __asan_default_suppressions() {
#if defined(__clang__) && __clang_major__ == 22 \
	&& defined(_GLIBCXX_RELEASE) && _GLIBCXX_RELEASE == 16
	return "alloc_dealloc_mismatch:std::__stable_sort\n";
#else
	return "";
#endif
}

#endif // __IDNI__PARSER__TESTS__FUZZ__FUZZ_ASAN_OPTIONS_H__
