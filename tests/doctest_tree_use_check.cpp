// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"

#include <array>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define TREE_USE_CHECK_TEST 1
#endif
#if defined(TREE_USE_CHECK_TEST) && !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#	define TREE_USE_CHECK_CHILD 1
#	include <csignal>
#	include <poll.h>
#	include <sys/resource.h>
#	include <sys/wait.h>
#	include <unistd.h>
#endif

using namespace idni;

#ifdef TREE_USE_CHECK_TEST

namespace {

using clk = std::chrono::steady_clock;
using pnode = pnode_type<char>;
using fnode = forest<pnode>::node;

constexpr auto bound = std::chrono::seconds(10);
constexpr int rounds = 2000;

pnode pn(char c, size_t at) { return pnode(lit<char>(c), { at, at + 1 }); }

bool wait_for(const std::atomic<bool>& flag) {
	const auto end = clk::now() + bound;
	while (!flag.load()) {
		if (clk::now() > end) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return true;
}

// The gc of the first thread blocks in a callback, so it stays inside the
// store while the main thread calls enter().
template <typename Tree, typename V, typename F>
void enter_beside_gc(const V& garbage, F enter) {
	std::atomic<bool> inside{ false }, release{ false };
	Tree::get(garbage, nullptr, nullptr);
	Tree::gc_callbacks.push_back([&](const gc_live&) {
		inside = true;
		wait_for(release);
	});
	std::thread first([] { Tree::gc(); });
	if (wait_for(inside)) enter();
	release = true;
	first.join();
}

std::shared_ptr<grammar<char>> grammar_of_a() {
	auto nts = std::make_shared<nonterminals<char>>();
	const auto start = (*nts)("start");
	prods<char> ps, a('a');
	ps(start, a);
	char_class_fns<char> cc;
	return std::make_shared<grammar<char>>(
		nts, ps, start, cc, grammar<char>::options{});
}

bool parses_a(parser<char>::parse_options o = {}) {
	const auto g = grammar_of_a();
	parser<char> p(*g);
	return p.parse("a", 1, o).found;
}

// The first thread stops at the end of the recognition of its parse,
// outside each store call, while the main thread calls enter().
template <typename F>
void enter_beside_parse(F enter) {
	std::atomic<bool> inside{ false }, release{ false };
	parser<char>::parse_options o;
	o.on_recognition_end = [&](const parser<char>&) {
		inside = true;
		wait_for(release);
	};
	std::thread first([&o] { parses_a(o); });
	if (wait_for(inside)) enter();
	release = true;
	first.join();
}

#ifdef TREE_USE_CHECK_CHILD

const std::string stop_line =
	"tree store: two threads at the same time with tree_store_lock off";

struct child_result {
	bool exited = false;
	int code = -1;
	bool aborted = false;
	bool timed_out = false;
	std::string err;
};

// Runs body in a child process and gives its end and its stderr. The child
// is killed after the bound, so a hang ends the case.
template <typename F>
child_result run_child(F body) {
	child_result res;
	int fds[2];
	REQUIRE(::pipe(fds) == 0);
	const pid_t pid = ::fork();
	REQUIRE(pid >= 0);
	if (pid == 0) {
		::close(fds[0]);
		::dup2(fds[1], 2);
		// the stop of the check is the result, not a crash of the test
		std::signal(SIGABRT, SIG_DFL);
		const rlimit no_core{ 0, 0 };
		::setrlimit(RLIMIT_CORE, &no_core);
		body();
		::_exit(0);
	}
	::close(fds[1]);
	const auto end = clk::now() + 2 * bound;
	char buf[256];
	for (;;) {
		const auto left = std::chrono::duration_cast<
			std::chrono::milliseconds>(end - clk::now()).count();
		if (left <= 0) { res.timed_out = true; break; }
		pollfd p{ fds[0], POLLIN, 0 };
		if (::poll(&p, 1, int(left)) <= 0) continue;
		const ssize_t n = ::read(fds[0], buf, sizeof buf);
		if (n <= 0) break;
		res.err.append(buf, size_t(n));
	}
	::close(fds[0]);
	if (res.timed_out) ::kill(pid, SIGKILL);
	int status = 0;
	REQUIRE(::waitpid(pid, &status, 0) == pid);
	res.exited = WIFEXITED(status);
	if (res.exited) res.code = WEXITSTATUS(status);
	res.aborted = WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
	return res;
}

void check_stop(const child_result& r) {
	CHECK_FALSE(r.timed_out);
	CHECK(r.aborted);
	CHECK(r.err.find(stop_line) != std::string::npos);
}

#endif // TREE_USE_CHECK_CHILD

} // namespace

TEST_SUITE("tree store use check") {

#ifdef TREE_USE_CHECK_CHILD
TEST_CASE("two threads in one store with the lock off stop the process") {
	using bt = bintree<int>;
	REQUIRE_FALSE(tree_store_lock);
	SUBCASE("get") {
		check_stop(run_child([] {
			enter_beside_gc<bt>(-1, [] {
				for (int i = 0; i < rounds; ++i)
					bt::get(i, nullptr, nullptr);
			});
		}));
	}
	SUBCASE("geth") {
		check_stop(run_child([] {
			const tref t = bt::get(-2, nullptr, nullptr);
			[[maybe_unused]] const htref h = bt::geth(t);
			enter_beside_gc<bt>(-1, [t] { bt::geth(t); });
		}));
	}
	SUBCASE("gc") {
		check_stop(run_child([] {
			enter_beside_gc<bt>(-1, [] { bt::gc(); });
		}));
	}
	SUBCASE("node_count") {
		check_stop(run_child([] {
			enter_beside_gc<bt>(-1, [] { bt::node_count(); });
		}));
	}
	SUBCASE("a new forest node") {
		using pt = bintree<pnode>;
		check_stop(run_child([] {
			enter_beside_gc<pt>(pn('x', 0), [] {
				for (size_t i = 0; i < size_t(rounds); ++i)
					fnode n = pn('a', i);
			});
		}));
	}
	SUBCASE("the end of a forest node handle") {
		using pt = bintree<pnode>;
		check_stop(run_child([] {
			auto* held = new fnode(pn('b', 0));
			enter_beside_gc<pt>(pn('x', 0), [held] { delete held; });
		}));
	}
	SUBCASE("the size of the forest node map") {
		using pt = bintree<pnode>;
		check_stop(run_child([] {
			enter_beside_gc<pt>(pn('x', 0), [] {
				[[maybe_unused]] const size_t n = pn('a', 0)._mpsize();
			});
		}));
	}
	SUBCASE("set_hook") {
		using lt = lcrs_tree<int>;
		check_stop(run_child([] {
			enter_beside_gc<bt>(-1, [] {
				lt::set_hook([](const int&, const tref*, size_t, tref) {
					return tref(nullptr);
				});
			});
		}));
	}
	SUBCASE("a tree node through a hook that makes no node") {
		using lt = lcrs_tree<int>;
		check_stop(run_child([] {
			lt::set_hook([](const int&, const tref*, size_t, tref) {
				return tref(nullptr);
			});
			enter_beside_gc<bt>(-1, [] {
				lt::get(5, static_cast<const tref*>(nullptr), 0, nullptr);
			});
		}));
	}
	SUBCASE("get beside a parse") {
		using pt = bintree<pnode>;
		check_stop(run_child([] {
			enter_beside_parse([] { pt::get(pn('z', 0), nullptr, nullptr); });
		}));
	}
}
#endif // TREE_USE_CHECK_CHILD

TEST_CASE("threads one after the other with the lock off pass") {
	using bt = bintree<int>;
	REQUIRE_FALSE(tree_store_lock);
	auto use = [](int base) {
		std::vector<htref> held;
		for (int i = 0; i < rounds; ++i)
			held.push_back(bt::geth(bt::get(base + i, nullptr, nullptr)));
		std::vector<fnode> nodes;
		for (size_t i = 0; i < size_t(rounds); ++i)
			nodes.push_back(pn('c', size_t(base) + i));
		nodes.clear();
		held.clear();
		bt::gc();
		return bt::node_count();
	};
	for (int t = 0; t < 3; ++t) {
		size_t count = 0;
		std::thread([&] { count = use(t * rounds); }).join();
		CHECK(count == 0);
	}
}

TEST_CASE("a gc callback that makes a node on the same thread passes") {
	using bt = bintree<unsigned>;
	REQUIRE_FALSE(tree_store_lock);
	std::atomic<bool> nest{ false };
	tref made = nullptr;
	bt::gc_callbacks.push_back([&](const gc_live&) {
		if (nest) made = bt::get(7u, nullptr, nullptr);
	});
	bt::get(1u, nullptr, nullptr);
	nest = true;
	bt::gc();
	nest = false;
	bt::gc_callbacks.pop_back();
	CHECK(made != nullptr);
}

TEST_CASE("a parse and then a parse on a new thread with the lock off pass") {
	REQUIRE_FALSE(tree_store_lock);
	CHECK(parses_a());
	bool found = false;
	std::thread([&found] { found = parses_a(); }).join();
	CHECK(found);
	std::thread([&found] { found = parses_a(); }).join();
	CHECK(found);
}

TEST_CASE("two threads in one store with the lock on pass") {
	using bt = bintree<long>;
	tree_store_lock = true;
	std::atomic<bool> go{ false };
	std::atomic<int> wrong{ 0 };
	auto use = [&](long base) {
		while (!go.load()) std::this_thread::yield();
		for (long i = 0; i < rounds; ++i) {
			const tref t = bt::get(base + i, nullptr, nullptr);
			if (bt::get(t).value != base + i) ++wrong;
		}
	};
	std::thread a(use, 0L), b(use, long(rounds));
	go = true;
	a.join();
	b.join();
	tree_store_lock = false;
	CHECK(wrong == 0);
}

} // TEST_SUITE

#endif // TREE_USE_CHECK_TEST
