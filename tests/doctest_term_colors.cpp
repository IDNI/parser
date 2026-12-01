// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The colour switch idni::TC is one object for the whole program. This file
// and doctest_term_colors_unit.cpp are two translation units of one test
// program: a value set in one of them must be the value the other one reads.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/term_colors.h"

#include <string>

// defined in doctest_term_colors_unit.cpp
const idni::term::colors* unit_switch();
bool unit_colors_enabled();
std::string unit_red();
void unit_set_colors(bool on);

TEST_SUITE("term colors") {

	TEST_CASE("both units name the same switch") {
		CHECK(unit_switch() == &idni::TC);
	}

	TEST_CASE("the other unit sees a value set in this unit") {
		idni::TC.set(false);
		CHECK_FALSE(unit_colors_enabled());
		CHECK(unit_red().empty());
		idni::TC.set(true);
		CHECK(unit_colors_enabled());
		CHECK(unit_red() == "\x1b[31m");
	}

	TEST_CASE("this unit sees a value set in the other unit") {
		unit_set_colors(false);
		CHECK_FALSE(idni::TC.enabled);
		CHECK(idni::TC.RED().empty());
		unit_set_colors(true);
		CHECK(idni::TC.enabled);
		CHECK(idni::TC.RED() == "\x1b[31m");
	}
}
