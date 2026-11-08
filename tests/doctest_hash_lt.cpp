// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// Regression: parser.h must compile when using namespace std precedes it.
// Clang would read x.hash < as std::hash< without parentheses.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

using namespace std;

#include "parser.h"
#include "testing.h"

using namespace idni;

TEST_SUITE("pack_less with using namespace std") {

	TEST_CASE("auto-disambiguation instantiates pack_less") {
		const string src =
			"@use char classes alpha.\n"
			"start => stmt.\n"
			"stmt  => word | stmt __ word.\n"
			"word  => alpha+.\n"
			"__    => ' '.\n";
		nonterminals<char> nts;
		auto gr = tgf<char>::from_string(nts, src);
		REQUIRE(gr.has_value());
		grammar<char> g(std::move(gr).value());
		parser<char, char> p(g);
		const string in = "a b";
		auto r = p.parse(in.c_str(), in.size());
		CHECK(r.found);
	}

}
