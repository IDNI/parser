// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "format/json/json.h"

#include <atomic>
#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define JSON_THREADS_TEST 1
#	include <thread>
#endif

using namespace idni;
using namespace idni::format::json;

using jt = idni::format::json::tree;

// All threads make trees in the shared store.
[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

#ifdef JSON_THREADS_TEST

namespace {

constexpr size_t readers = 4;
constexpr size_t reads_per_reader = 300;
constexpr size_t keep_every = 50;
// The kept handles hold a few hundred nodes, so a store above this size
// after the last gc lost no garbage.
constexpr size_t node_limit = 4096;

const std::vector<std::string> texts{
	R"({"a":[1,[2,[3,{"b":null}]]],"c":{"d":true,"e":[]}})",
	R"([[],[{}],[[["x"]]],{"k":[{"l":[false]}]}])",
	R"({"big":9007199254740993,"neg":-9223372036854775808})",
	R"("tab\tnl\nq\"ué😀\\")",
	R"({"name":"a\"b","user":"bob"})",
	R"({"list":[1.5,-2e10,0.0,"x"],"n":12345678901234567890})",
	R"({"a":1,})",
	R"([NaN,1,-Infinity])",
};

// The printed value of a read, or no value for a read that failed.
std::optional<std::string> read_once(const std::string& text,
	const read_options& o)
{
	auto r = jt::get(text, o);
	if (!r.has_value()) return std::nullopt;
	return jt::get(r.value()).to_str();
}

struct kept {
	htref handle;
	std::string printed;
};

std::string utf8(char32_t c) {
	std::string s;
	if (c < 0x80) s += static_cast<char>(c);
	else if (c < 0x800) {
		s += static_cast<char>(0xc0 | (c >> 6));
		s += static_cast<char>(0x80 | (c & 0x3f));
	} else if (c < 0x10000) {
		s += static_cast<char>(0xe0 | (c >> 12));
		s += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
		s += static_cast<char>(0x80 | (c & 0x3f));
	} else {
		s += static_cast<char>(0xf0 | (c >> 18));
		s += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
		s += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
		s += static_cast<char>(0x80 | (c & 0x3f));
	}
	return s;
}

} // namespace

TEST_SUITE("json threads") {
	TEST_CASE("four readers and a gc thread share the tree store") {
		read_options standard;
		read_options nonfinite;
		nonfinite.nonfinite = true;
		// The expected outcomes come from the main thread before the
		// threads start.
		std::vector<std::optional<std::string>> expect_standard,
			expect_nonfinite;
		{
			bintree<format::json::node>::gc_pause pause;
			for (const auto& t : texts) {
				expect_standard.push_back(read_once(t, standard));
				expect_nonfinite.push_back(read_once(t, nonfinite));
			}
		}
		REQUIRE_FALSE(expect_standard[6].has_value());
		REQUIRE_FALSE(expect_standard[7].has_value());
		REQUIRE(expect_nonfinite[7].has_value());
		for (size_t i = 0; i < texts.size(); ++i) if (i != 6 && i != 7)
			REQUIRE(expect_standard[i].has_value());

		std::atomic<size_t> mismatches{ 0 };
		std::mutex first_mismatch_mutex;
		std::string first_mismatch;
		std::vector<std::vector<kept>> keeps(readers);
		std::atomic<size_t> running{ readers };

		auto reader = [&](size_t id) {
			const bool nf = id == readers - 1;
			const auto& o = nf ? nonfinite : standard;
			const auto& expect = nf ? expect_nonfinite : expect_standard;
			for (size_t n = 0; n < reads_per_reader; ++n) {
				const size_t i = (n + id) % texts.size();
				bintree<format::json::node>::gc_pause pause;
				auto r = jt::get(texts[i], o);
				std::optional<std::string> printed;
				if (r.has_value()) printed = jt::get(r.value()).to_str();
				if (printed != expect[i]) {
					if (mismatches++ == 0) {
						std::lock_guard lock(first_mismatch_mutex);
						first_mismatch = texts[i];
					}
				}
				if (n % keep_every == 0 && r.has_value())
					keeps[id].push_back({ jt::geth(r.value()),
						*printed });
			}
			--running;
		};

		std::atomic<size_t> gc_runs{ 0 };
		std::thread collector([&] {
			while (running.load() != 0) {
				jt::gc();
				jt::gc_if_grown();
				++gc_runs;
				std::this_thread::yield();
			}
		});
		std::vector<std::thread> threads;
		for (size_t id = 0; id < readers; ++id)
			threads.emplace_back(reader, id);
		for (auto& t : threads) t.join();
		collector.join();

		CHECK(mismatches.load() == 0);
		CHECK(first_mismatch == "");
		CHECK(gc_runs.load() > 0);
		size_t kept_count = 0;
		for (const auto& v : keeps) for (const auto& k : v) {
			++kept_count;
			CHECK(jt::get(k.handle->get()).to_str() == k.printed);
		}
		CHECK(kept_count > 0);
		jt::gc();
		const std::string counts = "nodes after the last gc: "
			+ std::to_string(jt::m_size()) + ", kept handles: "
			+ std::to_string(kept_count) + ", gc runs: "
			+ std::to_string(gc_runs.load());
		MESSAGE(counts);
		CHECK(jt::m_size() < node_limit);
	}

	TEST_CASE("readers on threads see characters that no parse saw") {
		// Each new character adds a char-class production to the
		// grammar of the parser, so no parse runs on the main thread.
		constexpr size_t new_readers = 4;
		constexpr size_t new_reads = 64;
		constexpr size_t chars_per_read = 8;
		constexpr char32_t first_char = 0x4e00;
		std::atomic<size_t> waiting{ new_readers };
		std::atomic<size_t> mismatches{ 0 };
		auto reader = [&](size_t id) {
			const char32_t base = first_char
				+ static_cast<char32_t>(id * new_reads * chars_per_read);
			--waiting;
			while (waiting.load() != 0) std::this_thread::yield();
			for (size_t n = 0; n < new_reads; ++n) {
				std::string value;
				for (size_t k = 0; k < chars_per_read; ++k)
					value += utf8(base + static_cast<char32_t>(
						n * chars_per_read + k));
				bintree<format::json::node>::gc_pause pause;
				auto r = jt::get(std::string_view("\"" + value + "\""));
				if (!r.has_value()) { ++mismatches; continue; }
				const auto& t = jt::get(r.value());
				if (!t.is_string() || t.get_string() != value)
					++mismatches;
			}
		};
		std::vector<std::thread> threads;
		for (size_t id = 0; id < new_readers; ++id)
			threads.emplace_back(reader, id);
		for (auto& t : threads) t.join();
		CHECK(mismatches.load() == 0);
	}
}

#endif
