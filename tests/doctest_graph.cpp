// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/graph.h"

#include <set>

using namespace std;
using namespace idni;

static size_t component_count(const vector<size_t>& comp) {
	set<size_t> ids(comp.begin(), comp.end());
	return ids.size();
}

TEST_SUITE("graph helper: negated SCCs") {

	TEST_CASE("no edge") {
		vector<vector<graph_edge>> out(3);
		const vector<size_t> comp = components(out);
		REQUIRE(comp.size() == out.size());
		CHECK(component_count(comp) == out.size());
		const vector<bool> cyc = negated_cycles(out, comp);
		REQUIRE(cyc.size() == out.size());
		for (size_t v = 0; v != out.size(); ++v)
			CHECK(!cyc[comp[v]]);
	}

	TEST_CASE("self edge without negation") {
		vector<vector<graph_edge>> out(1);
		out[0].push_back({ 0, false });
		const vector<size_t> comp = components(out);
		REQUIRE(comp.size() == out.size());
		CHECK(component_count(comp) == 1);
		const vector<bool> cyc = negated_cycles(out, comp);
		REQUIRE(cyc.size() == 1);
		CHECK(!cyc[0]);
	}

	TEST_CASE("self edge with negation") {
		vector<vector<graph_edge>> out(1);
		out[0].push_back({ 0, true });
		const vector<size_t> comp = components(out);
		REQUIRE(comp.size() == out.size());
		CHECK(component_count(comp) == 1);
		const vector<bool> cyc = negated_cycles(out, comp);
		REQUIRE(cyc.size() == 1);
		CHECK(cyc[0]);
	}

	TEST_CASE("one three-node cycle with one negated edge") {
		vector<vector<graph_edge>> out(3);
		out[0].push_back({ 1, false });
		out[1].push_back({ 2, true });
		out[2].push_back({ 0, false });
		const vector<size_t> comp = components(out);
		REQUIRE(comp.size() == out.size());
		CHECK(component_count(comp) == 1);
		const vector<bool> cyc = negated_cycles(out, comp);
		REQUIRE(cyc.size() == 1);
		CHECK(cyc[0]);
	}

	TEST_CASE("two separate cycles") {
		vector<vector<graph_edge>> out(4);
		out[0].push_back({ 1, true });
		out[1].push_back({ 0, false });
		out[2].push_back({ 3, false });
		out[3].push_back({ 2, false });
		const vector<size_t> comp = components(out);
		REQUIRE(comp.size() == out.size());
		CHECK(component_count(comp) == 2);
		const vector<bool> cyc = negated_cycles(out, comp);
		REQUIRE(cyc.size() == 2);
		CHECK(cyc[comp[0]]);
		CHECK(cyc[comp[1]]);
		CHECK(!cyc[comp[2]]);
		CHECK(!cyc[comp[3]]);
	}

	TEST_CASE("negated edge leaving a component does not mark it cyclic") {
		vector<vector<graph_edge>> out(3);
		out[0].push_back({ 1, false });
		out[1].push_back({ 0, false });
		out[1].push_back({ 2, true });
		const vector<size_t> comp = components(out);
		REQUIRE(comp.size() == out.size());
		CHECK(component_count(comp) == 2);
		const vector<bool> cyc = negated_cycles(out, comp);
		REQUIRE(cyc.size() == 2);
		for (size_t v = 0; v != out.size(); ++v)
			CHECK(!cyc[comp[v]]);
	}

	TEST_CASE("long chain of 100000 nodes") {
		const size_t n = 100000;
		vector<vector<graph_edge>> out(n);
		for (size_t i = 0; i + 1 != n; ++i)
			out[i].push_back({ i + 1, false });
		const vector<size_t> comp = components(out);
		REQUIRE(comp.size() == out.size());
		CHECK(component_count(comp) == out.size());
		const vector<bool> cyc = negated_cycles(out, comp);
		REQUIRE(cyc.size() == out.size());
		for (bool x : cyc) CHECK(!x);
	}
}
