#include "dependent.h"
#include "fixture.h"

int dependent_value(void) { return fixture_value() + 1; }
