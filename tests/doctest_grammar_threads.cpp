// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "parser.h"
#include "recoders.h"
#include "first_sets_testing.h"

#include <atomic>
#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <vector>

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define GRAMMAR_THREADS_TEST 1
#	include <thread>
#endif

using namespace idni;

[[maybe_unused]] static const bool tree_lock_on = (tree_store_lock = true);

#ifdef GRAMMAR_THREADS_TEST

namespace {

constexpr size_t threads_count = 4;

// Each thread owns its grammar, and all grammars share one name table, as
// the thread_instance() parsers of a generated parser do.
template <typename T>
std::vector<std::unique_ptr<grammar<char, T>>> load_grammars(
	nonterminals<char, T>& nts, const std::string& src, bool derive)
{
	std::vector<std::unique_ptr<grammar<char, T>>> gs;
	for (size_t i = 0; i < threads_count; ++i) {
		auto loaded = tgf<char, T>::from_string(nts, src);
		REQUIRE(loaded.has_value());
		gs.push_back(std::make_unique<grammar<char, T>>(
			std::move(loaded).value()));
		gs.back()->derive_char_classes(derive);
	}
	return gs;
}

// Starts fn on each thread at the same time, so the first parses overlap.
template <typename F>
void run_threads(F fn) {
	std::atomic<size_t> waiting{ threads_count };
	std::vector<std::thread> ts;
	for (size_t id = 0; id < threads_count; ++id)
		ts.emplace_back([&, id] {
			--waiting;
			while (waiting.load() != 0) std::this_thread::yield();
			fn(id);
		});
	for (auto& t : ts) t.join();
}

std::string utf8(char32_t c) {
	std::string s;
	if (c < 0x80) s += static_cast<char>(c);
	else if (c < 0x800) {
		s += static_cast<char>(0xc0 | (c >> 6));
		s += static_cast<char>(0x80 | (c & 0x3f));
	} else {
		s += static_cast<char>(0xe0 | (c >> 12));
		s += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
		s += static_cast<char>(0x80 | (c & 0x3f));
	}
	return s;
}

} // namespace

TEST_SUITE("grammar threads") {
	TEST_CASE("binarized parses on threads make their own temporaries") {
		nonterminals<char> nts;
		auto gs = load_grammars<char>(nts,
			"start => a b c d e. a => 'a'. b => 'b'. c => 'c'."
			" d => 'd'. e => 'e'.", false);
		const std::string text = "abcde";
		const std::set<std::string> shaped_names{
			"start", "a", "b", "c", "d", "e" };
		constexpr size_t rounds = 50;
		std::atomic<size_t> mismatches{ 0 };
		run_threads([&](size_t id) {
			parser<char>::options o;
			o.binarize = true;
			parser<char> p(*gs[id], o);
			for (size_t n = 0; n < rounds; ++n) {
				const auto path = n % 2 ? parse_tree_path::bintree_path
					: parse_tree_path::forest_path;
				auto r = p.parse(text.data(), text.size(),
					{ .tree_path = path, .enable_gc = false });
				if (!r.found) { ++mismatches; continue; }
				auto temporary = [](const lit<char>& l) {
					return l.nt() && l.to_std_string().starts_with("__B_");
				};
				// the bintree of a forest has the temporaries inlined
				size_t temporaries = 0;
				if (path == parse_tree_path::forest_path)
					r.get_forest()->traverse(
						[&](const parser<char>::pforest::node& x) {
							if (temporary(x->first)) ++temporaries;
						});
				else for (const auto& e : testing::tree_snapshot<char,
					char>(r.get_bintree()))
						if (e.is_nt && e.literal.starts_with("__B_"))
							++temporaries;
				std::set<std::string> names;
				for (const auto& e : testing::tree_snapshot<char,
					char>(r.get_shaped_bintree()))
						if (e.is_nt) names.insert(e.literal);
				if (temporaries == 0 || names != shaped_names)
					++mismatches;
			}
		});
		CHECK(mismatches.load() == 0);
	}

	TEST_CASE("char-class parses on threads see characters that no parse saw") {
		nonterminals<char, char32_t> nts;
		auto gs = load_grammars<char32_t>(nts,
			"@use char class any.\nstart => any start | any.", true);
		constexpr size_t reads = 32;
		constexpr size_t chars_per_read = 8;
		constexpr char32_t first_char = 0x6000;
		std::atomic<size_t> mismatches{ 0 };
		run_threads([&](size_t id) {
			parser<char, char32_t> p(*gs[id],
				default_parser_options<char, char32_t>());
			const char32_t base = first_char
				+ static_cast<char32_t>(id * reads * chars_per_read);
			for (size_t n = 0; n < reads; ++n) {
				std::string text;
				for (size_t k = 0; k < chars_per_read; ++k)
					text += utf8(base + static_cast<char32_t>(
						n * chars_per_read + k));
				auto r = p.parse(text.data(), text.size());
				if (!r.found) { ++mismatches; continue; }
				// each character is one terminal leaf of its own
				std::set<std::string> leaves;
				size_t classes = 0;
				for (const auto& e : testing::tree_snapshot<char,
					char32_t>(r.get_bintree()))
				{
					if (!e.is_nt && !e.is_null) leaves.insert(e.literal);
					if (e.is_nt && e.literal == "any") ++classes;
				}
				if (leaves.size() != chars_per_read
					|| classes != chars_per_read) ++mismatches;
			}
		});
		CHECK(mismatches.load() == 0);
	}
}

#endif
