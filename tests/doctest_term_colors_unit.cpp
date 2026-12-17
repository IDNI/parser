// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The second translation unit of doctest_term_colors: it reads and sets the
// colour switch idni::TC from here, away from the test cases.

#include "utility/term_colors.h"

#include <string>

const idni::term::colors* unit_switch() { return &idni::TC; }

bool unit_colors_enabled() { return idni::TC.enabled; }

std::string unit_red() { return idni::TC.RED(); }

void unit_set_colors(bool on) { idni::TC.set(on); }
