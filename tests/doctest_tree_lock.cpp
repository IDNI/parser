// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "utility/tree.h"

#include <atomic>
#include <chrono>
#include <thread>
#include <type_traits>
#include <vector>

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define TREE_LOCK_TEST 1
#endif

using namespace idni;

[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

#ifdef TREE_LOCK_TEST

namespace {

using clk = std::chrono::steady_clock;
// the lock type of the store, so the test checks what the store uses
using store_lock = std::remove_reference_t<decltype(bintree<int>::mutex())>;

constexpr auto bound = std::chrono::seconds(5);

// Waits at most twice the bound of the probe, so a failed case still ends.
bool wait_for(const std::atomic<bool>& flag) {
	const auto end = clk::now() + 2 * bound;
	while (!flag.load()) {
		if (clk::now() > end) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return true;
}

} // namespace

TEST_SUITE("tree_lock") {

TEST_CASE("a waiting writer goes before a new reader" * doctest::timeout(30)) {
	store_lock l;
	std::atomic<int> seq{ 0 };
	std::atomic<int> writer_pos{ 0 }, reader_pos{ 0 };
	std::atomic<bool> probed{ false };
	std::atomic<bool> refused{ false }, refused_again{ false };

	l.lock_shared();
	std::thread writer([&] {
		l.lock();
		writer_pos = ++seq;
		l.unlock();
	});
	std::thread reader([&] {
		// the writer waits once a new reader is refused
		const auto end = clk::now() + bound;
		while (clk::now() < end) {
			if (!l.try_lock_shared()) { refused = true; break; }
			l.unlock_shared();
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		if (refused) {
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			refused_again = !l.try_lock_shared();
			if (!refused_again) l.unlock_shared();
		}
		probed = true;
		l.lock_shared();
		reader_pos = ++seq;
		l.unlock_shared();
	});
	CHECK(wait_for(probed));
	CHECK(refused);
	CHECK(refused_again);
	l.unlock_shared();
	writer.join();
	reader.join();
	CHECK(writer_pos == 1);
	CHECK(reader_pos == 2);
}

TEST_CASE("readers that wait behind two writers get the lock after them"
	* doctest::timeout(30))
{
	store_lock l;
	constexpr int readers = 2;
	std::atomic<int> seq{ 0 };
	std::atomic<int> second_pos{ 0 };
	std::atomic<int> started{ 0 };
	std::vector<int> reader_pos(readers, 0);

	l.lock();
	std::thread second([&] {
		l.lock();
		second_pos = ++seq;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		l.unlock();
	});
	const auto end = clk::now() + bound;
	while (l.waiting_writers() == 0 && clk::now() < end)
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	const size_t waiting = l.waiting_writers();
	CHECK(waiting == 1);
	// a REQUIRE here ends the program, because the writer thread still runs
	if (waiting != 1) {
		l.unlock();
		second.join();
		return;
	}
	std::vector<std::thread> ts;
	for (int r = 0; r < readers; ++r) ts.emplace_back([&, r] {
		++started;
		l.lock_shared();
		reader_pos[size_t(r)] = ++seq;
		l.unlock_shared();
	});
	while (started.load() < readers && clk::now() < end)
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	// long enough for the readers to end their spin and sleep
	std::this_thread::sleep_for(std::chrono::milliseconds(20));
	const int first_pos = ++seq;
	l.unlock();
	second.join();
	for (auto& t : ts) t.join();
	CHECK(first_pos == 1);
	CHECK(second_pos == 2);
	for (int p : reader_pos) CHECK(p > 2);
}

TEST_CASE("a held lock refuses a try of the other kind" * doctest::timeout(30)) {
	store_lock l;
	l.lock_shared();
	std::atomic<bool> got{ true };
	std::thread([&] { got = l.try_lock(); if (got) l.unlock(); }).join();
	CHECK_FALSE(got);
	l.unlock_shared();

	CHECK(l.try_lock());
	std::thread([&] {
		got = l.try_lock_shared();
		if (got) l.unlock_shared();
	}).join();
	CHECK_FALSE(got);
	l.unlock();

	CHECK(l.try_lock_shared());
	l.unlock_shared();
}

TEST_CASE("a writer of the store finishes beside readers" * doctest::timeout(120)) {
	using bt = bintree<int>;
	constexpr int known = 1024;
	constexpr int readers = 3;
	constexpr long lookups = 500'000;
	constexpr int inserts = 500;
	std::vector<htref> held;
	std::vector<tref> nodes;
	for (int i = 0; i < known; ++i) {
		nodes.push_back(bt::get(i, nullptr, nullptr));
		held.push_back(bt::geth(nodes.back()));
	}
	std::atomic<bool> go{ false };
	std::atomic<long> wrong{ 0 };
	std::vector<std::thread> ts;
	for (int r = 0; r < readers; ++r) ts.emplace_back([&, r] {
		while (!go.load()) std::this_thread::yield();
		for (long i = 0; i < lookups; ++i) {
			const auto v = static_cast<size_t>((i * 7 + r) % known);
			if (bt::get(int(v), nullptr, nullptr) != nodes[v]) ++wrong;
		}
	});
	std::vector<tref> added;
	go = true;
	for (int i = 0; i < inserts; ++i) {
		added.push_back(bt::get(known + i, nullptr, nullptr));
		held.push_back(bt::geth(added.back()));
	}
	for (auto& t : ts) t.join();
	CHECK(wrong == 0);
	REQUIRE(added.size() == size_t(inserts));
	for (size_t i = 0; i < added.size(); ++i)
		CHECK(bt::get(known + int(i), nullptr, nullptr) == added[i]);
}

} // TEST_SUITE

#endif // TREE_LOCK_TEST
