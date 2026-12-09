// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <cstddef>
#include <memory>
#include <string>

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define FOREST_THREADS_TEST 1
#	include <thread>
#endif

using namespace idni;

[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

#ifdef FOREST_THREADS_TEST

namespace {

constexpr size_t rounds = 200;

// Each thread owns its grammar, and the grammars share one name table, as
// thread_instance() does. The forest node ids are one map for the process.
std::shared_ptr<grammar<char>> own_grammar(
	const std::shared_ptr<nonterminals<char>>& nts)
{
	auto start = (*nts)("S");
	prods<char> ps, la('a'), lb('b');
	ps(start, la);
	ps(start, lb);
	char_class_fns<char> cc;
	return std::make_shared<grammar<char>>(
		nts, ps, start, cc, grammar<char>::options{});
}

void forest_round(parser<char>& p, const char* text, size_t len) {
	auto r = p.parse(text, len,
		{ .tree_path = parse_tree_path::forest_path,
			.enable_gc = false, .gc_lag = 1 });
	REQUIRE_MESSAGE(r.found, "parse failed");
	auto* f = r.get_forest();
	REQUIRE(f);
	CHECK(f->count_trees() >= 1);
	size_t visited = 0;
	using node = parser<char>::pforest::node;
	f->traverse([&](const node& n) {
		(void)n;
		++visited;
	});
	CHECK(visited > 0);
}

} // namespace

TEST_SUITE("forest threads") {
	TEST_CASE("two threads each build and destroy a forest") {
		const auto nts = std::make_shared<nonterminals<char>>();
		const std::shared_ptr<grammar<char>> gs[] = {
			own_grammar(nts), own_grammar(nts) };
		auto worker = [&](size_t pick) {
			parser<char> p(*gs[pick]);
			const char* inputs[] = { "a", "b" };
			const size_t len = 1;
			for (size_t n = 0; n < rounds; ++n)
				forest_round(p, inputs[pick], len);
		};
		std::thread t0(worker, 0);
		std::thread t1(worker, 1);
		t0.join();
		t1.join();
	}
}

#endif
