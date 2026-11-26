// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define FOREST_THREADS_TEST 1
#	include <chrono>
#	include <condition_variable>
#	include <future>
#	include <mutex>
#	include <thread>
#endif

using namespace idni;

[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

#ifdef FOREST_THREADS_TEST

namespace {

constexpr size_t rounds = 200;

using pnode = parser<char>::pnode;
using node = parser<char>::pforest::node;
using node_graph = parser<char>::pforest::node_graph;

// Each thread owns its grammar, and the grammars share one name table, as
// thread_instance() does.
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
	f->traverse([&](const node& n) {
		(void)n;
		++visited;
	});
	CHECK(visited > 0);
}

// S => S S | 'a' gives many trees for a short text.
std::shared_ptr<grammar<char>> ambiguous_grammar(
	const std::shared_ptr<nonterminals<char>>& nts)
{
	auto start = (*nts)("S");
	prods<char> ps, la('a');
	ps(start, prods<char>(start) + prods<char>(start));
	ps(start, la);
	char_class_fns<char> cc;
	grammar<char>::options o;
	o.auto_disambiguate = false;
	return std::make_shared<grammar<char>>(nts, ps, start, cc, o);
}

const std::string ambiguous_text = "aaaaaaa";

struct forest_shape {
	size_t trees = 0, nodes = 0, end = 0;
	bool operator==(const forest_shape&) const = default;
};

// The graph is a copy of the handles of the forest, so it outlives the result.
forest_shape ambiguous_parse(parser<char>& p, node_graph* keep = nullptr,
	node* root = nullptr)
{
	auto r = p.parse(ambiguous_text.data(), ambiguous_text.size(),
		{ .tree_path = parse_tree_path::forest_path });
	REQUIRE(r.found);
	auto* f = r.get_forest();
	REQUIRE(f);
	forest_shape s{ f->count_trees(), f->g.size(), f->root()->second[1] };
	if (keep) *keep = f->g;
	if (root) *root = f->root();
	return s;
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

	TEST_CASE("three threads give the forest of one thread") {
		const auto nts = std::make_shared<nonterminals<char>>();
		const auto g0 = ambiguous_grammar(nts);
		parser<char> p0(*g0);
		const forest_shape want = ambiguous_parse(p0);
		REQUIRE(want.trees == 132);
		std::vector<std::shared_ptr<grammar<char>>> gs;
		for (size_t i = 0; i != 3; ++i) gs.push_back(ambiguous_grammar(nts));
		std::vector<size_t> bad(3, 0);
		auto worker = [&](size_t t) {
			parser<char> p(*gs[t]);
			for (size_t n = 0; n != 50; ++n)
				if (!(ambiguous_parse(p) == want)) ++bad[t];
		};
		std::vector<std::thread> ts;
		for (size_t t = 0; t != 3; ++t) ts.emplace_back(worker, t);
		for (auto& t : ts) t.join();
		CHECK(bad == std::vector<size_t>(3, 0));
	}

	TEST_CASE("a forest node handle takes no lock of the tree store") {
		nonterminals<char> nts;
		const lit<char> x = nts("x");
		std::promise<void> done;
		auto made = done.get_future();
		std::thread t;
		{
			auto lock = bintree<pnode>::write_lock();
			t = std::thread([&] {
				{
					const node a = pnode(x, { 0, 1 });
					const node b = a;
				}
				done.set_value();
			});
			CHECK(made.wait_for(std::chrono::seconds(5))
				== std::future_status::ready);
		}
		t.join();
	}

	TEST_CASE("a forest node handle outlives its parse") {
		const auto nts = std::make_shared<nonterminals<char>>();
		const auto g = ambiguous_grammar(nts);
		parser<char> p(*g);
		node root;
		ambiguous_parse(p, nullptr, &root);
		CHECK(pnode()._mpsize() > 0);
		CHECK(root->first.nt());
		CHECK(root->second[0] == 0);
		CHECK(root->second[1] == ambiguous_text.size());
		const node& same = root;
		root = same;
		CHECK(root->second[1] == ambiguous_text.size());
		root = node();
		CHECK(pnode()._mpsize() == 0);
	}

	TEST_CASE("a forest node handle dies on another thread") {
		const auto nts = std::make_shared<nonterminals<char>>();
		const auto g = ambiguous_grammar(nts);
		std::mutex m;
		std::condition_variable cv;
		std::vector<node_graph> handed;
		bool finished = false;
		size_t bad = 0;
		std::thread maker([&] {
			parser<char> p(*g);
			const forest_shape want = ambiguous_parse(p);
			for (size_t n = 0; n != 100; ++n) {
				node_graph keep;
				if (!(ambiguous_parse(p, &keep) == want)) ++bad;
				std::lock_guard<std::mutex> lock(m);
				handed.push_back(std::move(keep));
				cv.notify_one();
			}
			std::lock_guard<std::mutex> lock(m);
			finished = true;
			cv.notify_one();
		});
		std::thread dropper([&] {
			for (;;) {
				std::vector<node_graph> doomed;
				{
					std::unique_lock<std::mutex> lock(m);
					cv.wait(lock, [&] {
						return finished || !handed.empty(); });
					if (handed.empty()) return;
					doomed.swap(handed);
				}
			}
		});
		maker.join();
		dropper.join();
		CHECK(bad == 0);
	}

	TEST_CASE("a forest node handle outlives its thread") {
		const auto nts = std::make_shared<nonterminals<char>>();
		const auto g = ambiguous_grammar(nts);
		node_graph keep;
		node root;
		forest_shape shape;
		std::thread t([&] {
			parser<char> p(*g);
			shape = ambiguous_parse(p, &keep, &root);
		});
		t.join();
		CHECK(keep.size() == shape.nodes);
		CHECK(root->second[1] == ambiguous_text.size());
		size_t ends = 0;
		for (const auto& [n, packs] : keep) {
			if (n->second[1] == ambiguous_text.size()) ++ends;
			for (const auto& pack : packs)
				for (const auto& c : pack)
					CHECK(c->second[1] <= ambiguous_text.size());
		}
		CHECK(ends > 0);
		keep.clear();
		root = node();
	}

	TEST_CASE("a thread drops its nodes after the last handle dies elsewhere") {
		const auto nts = std::make_shared<nonterminals<char>>();
		const auto g = ambiguous_grammar(nts);
		const lit<char> x = (*nts)("x");
		std::promise<node_graph> handed;
		std::promise<void> dropped;
		size_t before = 0, after = 0;
		// The owner checks before its end, because the end deletes the set.
		std::thread owner([&] {
			parser<char> p(*g);
			node_graph keep;
			ambiguous_parse(p, &keep);
			before = pnode()._mpsize();
			handed.set_value(std::move(keep));
			dropped.get_future().wait();
			const node n = pnode(x, { 0, 1 });
			after = pnode()._mpsize();
		});
		std::thread dropper([&] {
			{ node_graph doomed = handed.get_future().get(); }
			dropped.set_value();
		});
		dropper.join();
		owner.join();
		CHECK(before > 1);
		CHECK(after == 1);
	}
}

#endif
