// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TESTS__QUIET_DOCTEST_H__
#define __IDNI__PARSER__TESTS__QUIET_DOCTEST_H__

// A suite gets the main below, which reads the TGF_ variables as tgf does.
// With IDNI_PARSER_TEST_MAIN_LIBRARY, the doctest_main library holds the
// doctest implementation and this main, so each suite compiles them no more.
#ifdef DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#	undef DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#	ifndef IDNI_PARSER_TEST_MAIN_LIBRARY
#		define DOCTEST_CONFIG_IMPLEMENT
#		define IDNI_PARSER_TEST_MAIN
#	endif
#endif

// doctest.h is a third-party header, so the build reports none of its warnings
#if defined(__clang__)
#	pragma clang diagnostic push
#	pragma clang diagnostic ignored "-Weverything"
#elif defined(_MSC_VER)
#	pragma warning(push, 0)
#endif
#include <doctest/doctest.h>
#if defined(__clang__)
#	pragma clang diagnostic pop
#elif defined(_MSC_VER)
#	pragma warning(pop)
#endif

#ifdef IDNI_PARSER_TEST_MAIN
#include <iostream>
#include "parse_defaults.h"

int main(int argc, char** argv) {
	if (auto r = idni::load_parse_defaults("TGF_"); r.has_error()) {
		r.report().print(std::cerr);
		return 1;
	}
	return doctest::Context(argc, argv).run();
}
#endif // IDNI_PARSER_TEST_MAIN

#endif // __IDNI__PARSER__TESTS__QUIET_DOCTEST_H__
