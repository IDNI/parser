// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__TSAN_SKIP_H__
#define __IDNI__PARSER__TESTS__TSAN_SKIP_H__

#if defined(__SANITIZE_THREAD__)
#	define IDNI_PARSER_TEST_THREAD_SANITIZER 1
#elif defined(__has_feature)
#	if __has_feature(thread_sanitizer)
#		define IDNI_PARSER_TEST_THREAD_SANITIZER 1
#	endif
#endif

namespace idni::testing {

// The runtime of the thread sanitizer defines the global operator new, so a
// test cannot replace it there. The cases gated on this flag need a failed
// or a counted allocation.
#ifdef IDNI_PARSER_TEST_THREAD_SANITIZER
inline constexpr bool skip_under_thread_sanitizer = true;
#else
inline constexpr bool skip_under_thread_sanitizer = false;
#endif

} // namespace idni::testing

#endif // __IDNI__PARSER__TESTS__TSAN_SKIP_H__
