// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <atomic>
#include <string>

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define REPL_THREADS_TEST 1
#	include <thread>
#endif

#include "format/json/json.h"
#include "tgf/tgf_cli.h"
#include "utility/repl_evaluator_base.h"
#include "utility/tree.h"

using namespace idni;
using jt = format::json::tree;

[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

#ifdef REPL_THREADS_TEST

namespace {

constexpr size_t rounds = 200;

tgf_repl_evaluator::options quiet_repl_options() {
	tgf_repl_evaluator::options o;
	o.colors = false;
	o.json = true;
	return o;
}

} // namespace

TEST_SUITE("repl evaluator threads") {

	TEST_CASE("two threads eval and run REPL text in parallel") {
		tgf_repl_evaluator left(quiet_repl_options());
		tgf_repl_evaluator right(quiet_repl_options());
		std::atomic<size_t> failures{ 0 };

		auto eval_worker = [&] {
			for (size_t n = 0; n < rounds; ++n) {
				auto r = left.eval("version");
				if (!r.has_value() || r.value() != 0) ++failures;
				bintree<format::json::node>::gc();
			}
		};
		auto run_worker = [&] {
			for (size_t n = 0; n < rounds; ++n) {
				{
					bintree<format::json::node>::gc_pause pause;
					auto er = right.run("license");
					if (er.status != cmd_status::ok) ++failures;
				}
				std::this_thread::yield();
			}
		};

		std::thread a(eval_worker);
		std::thread b(run_worker);
		a.join();
		b.join();
		jt::gc_if_grown();

		CHECK(failures.load() == 0);
	}
}

#endif
