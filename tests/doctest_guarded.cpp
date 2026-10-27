// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// guarded<T> turns an exception into a report. This binary replaces the
// global operator new, so a test can make every allocation fail while the
// guard builds its report. No other test binary sees this hook.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"

#include <cstdlib>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "utility/diagnostics.h"
#include "parser_strings.h"

namespace {

bool fail_allocations = false;

} // namespace

void* operator new(std::size_t n) {
	if (fail_allocations) throw std::bad_alloc();
	if (void* p = std::malloc(n ? n : 1)) return p;
	throw std::bad_alloc();
}
// gcc pairs free() with the standard operator new, not with this one
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

using namespace idni;
using diagnostics::code;
using diagnostics::guarded;
using diagnostics::result;
using label = parser_strings::label;

namespace {

constexpr std::string_view message = "The step failed";

// The text attr @p key of the first error node, or "" when it has none.
std::string error_text_attr(const diagnostics::report& rep, int_t key) {
	auto i = rep.first_error_index();
	if (!i) return {};
	const diagnostics::node& n = rep.nodes()[*i];
	for (size_t k = n.attr_off; k != n.attr_off + n.attr_cnt; ++k) {
		const diagnostics::attr& a = rep.attrs()[k];
		if (a.key == key && a.kind == diagnostics::attr_kind::text)
			return std::string(rep.str(static_cast<int_t>(a.value)));
	}
	return {};
}

// Every allocation fails from the throw of @p x until guarded returns.
template <typename T, typename X>
result<T> guard_without_memory(X x) {
	auto r = guarded<T>([&]() -> result<T> {
		fail_allocations = true;
		throw x;
	}, code::io_error, message);
	fail_allocations = false;
	return r;
}

template <typename T>
void check_out_of_memory_state(const result<T>& r) {
	CHECK_FALSE(r.has_value());
	CHECK(r.has_error());
	CHECK(r.report().out_of_memory());
	CHECK(r.report().nodes().empty());
	CHECK(r.report().first_error_code() == code::out_of_memory);
	CHECK(r.report().first_error_message()
		== diagnostics::code_name(code::out_of_memory));
}

} // namespace

TEST_SUITE("guarded") {

TEST_CASE("a value passes through") {
	auto r = guarded<int>([]() -> result<int> {
		result<int> v;
		return v.with_value(5);
	}, code::io_error, message);
	REQUIRE(r.has_value());
	CHECK(r.value() == 5);
	CHECK_FALSE(r.has_error());
}

TEST_CASE("the report of fn passes through unchanged") {
	auto r = guarded<int>([]() -> result<int> {
		result<int> v;
		v.warning("a warning");
		return v.with_error(code::not_found, "no such key",
			{ { label::name, std::string_view("k") } });
	}, code::io_error, message);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::not_found);
	CHECK(r.report().first_error_message() == "no such key");
	CHECK(error_text_attr(r.report(), label::name) == "k");
	CHECK_FALSE(r.report().out_of_memory());
}

TEST_CASE("a bad_alloc gives out_of_memory") {
	auto r = guarded<int>([]() -> result<int> {
		throw std::bad_alloc();
	}, code::io_error, message);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::out_of_memory);
	CHECK(r.report().first_error_message()
		== diagnostics::code_name(code::out_of_memory));
	CHECK_FALSE(r.report().out_of_memory());
}

TEST_CASE("another exception gives the code, the message and what()") {
	auto r = guarded<int>([]() -> result<int> {
		throw std::runtime_error("disk full");
	}, code::io_error, message);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::io_error);
	CHECK(r.report().first_error_message() == message);
	CHECK(error_text_attr(r.report(), label::reason) == "disk full");
}

TEST_CASE("a thrown value that is no exception gives the code and the message") {
	auto r = guarded<int>([]() -> result<int> { throw 7; },
		code::io_error, message);
	CHECK_FALSE(r.has_value());
	CHECK(r.report().first_error_code() == code::io_error);
	CHECK(r.report().first_error_message() == message);
	CHECK(error_text_attr(r.report(), label::reason).empty());
}

TEST_CASE("a void result") {
	auto ok = guarded<void>([]() -> result<void> { return {}; },
		code::io_error, message);
	CHECK(ok.has_value());
	auto failed = guarded<void>([]() -> result<void> {
		throw std::logic_error("bad step");
	}, code::internal_error, message);
	CHECK_FALSE(failed.has_value());
	CHECK(failed.report().first_error_code() == code::internal_error);
	CHECK(error_text_attr(failed.report(), label::reason) == "bad step");
}

TEST_CASE("the report records out_of_memory when it cannot allocate") {
	SUBCASE("a runtime_error") {
		std::runtime_error e("disk full");
		check_out_of_memory_state(guard_without_memory<int>(e));
	}
	SUBCASE("a bad_alloc") {
		check_out_of_memory_state(
			guard_without_memory<int>(std::bad_alloc()));
	}
	SUBCASE("a thrown int") {
		check_out_of_memory_state(guard_without_memory<int>(7));
	}
	SUBCASE("a void result") {
		check_out_of_memory_state(guard_without_memory<void>(7));
	}
}

// The iterator debug of MSVC allocates in each default container.
#if !defined(_ITERATOR_DEBUG_LEVEL) || _ITERATOR_DEBUG_LEVEL == 0
TEST_CASE("a default report and a default result allocate nothing") {
	fail_allocations = true;
	{
		diagnostics::report rep;
		result<int> r;
		result<void> v;
		result<int> moved(std::move(r));
	}
	fail_allocations = false;
}
#endif

TEST_CASE("a copy and a move of a report keep the text index") {
	diagnostics::report rep;
	const auto k = rep.intern_dynamic("a text");
	diagnostics::report copy = rep;
	CHECK(copy.intern_dynamic("a text") == k);
	CHECK(copy.str(k) == "a text");
	diagnostics::report moved = std::move(rep);
	CHECK(moved.intern_dynamic("a text") == k);
	diagnostics::report appended;
	appended.append(copy);
	CHECK(appended.str(appended.intern_dynamic("a text")) == "a text");
	CHECK(appended.intern_dynamic("a text")
		== appended.intern_dynamic("a text"));
}

TEST_CASE("the fixed field of out_of_memory") {
	diagnostics::report rep;
	CHECK_FALSE(rep.has_error());
	CHECK(rep.empty());
	CHECK(rep.first_error_code() == code::unknown);
	rep.set_out_of_memory();
	CHECK(rep.has_error());
	CHECK_FALSE(rep.empty());
	CHECK(rep.out_of_memory());
	CHECK(rep.first_error_code() == code::out_of_memory);
	SUBCASE("a result prints the line of the field") {
		result<int> r;
		r.append(std::move(rep));
		std::ostringstream os;
		r.print(os);
		CHECK(os.str().find("Out of memory.") != std::string::npos);
	}
	SUBCASE("a print shows the label of the code once") {
		std::ostringstream all, pending;
		rep.print_pending(pending, term::colors(false));
		CHECK(pending.str() == "Out of memory.\n");
		rep.print(all, term::colors(false));
		CHECK(all.str().empty());
		std::ostringstream again;
		rep.reprint(again, term::colors(false));
		CHECK(again.str() == "Out of memory.\n");
	}
	SUBCASE("an error node comes first") {
		rep.error(code::not_found, "no such key");
		CHECK(rep.first_error_code() == code::not_found);
		std::ostringstream os;
		rep.print(os, term::colors(false));
		CHECK(os.str() == "no such key\nOut of memory.\n");
	}
	SUBCASE("an append keeps it") {
		diagnostics::report parent;
		parent.append(rep);
		CHECK(parent.has_error());
		CHECK(parent.out_of_memory());
		result<int> r;
		r.append(std::move(rep));
		CHECK(r.has_error());
		CHECK(r.report().first_error_code() == code::out_of_memory);
	}
	SUBCASE("a merge into a result keeps it") {
		result<int> r;
		CHECK_FALSE(r.merge_ok(diagnostics::fail<void>(std::move(rep))));
		CHECK(r.report().out_of_memory());
	}
	SUBCASE("a demotion makes it a warning") {
		rep.demote_errors_to_warnings();
		CHECK_FALSE(rep.has_error());
		CHECK_FALSE(rep.out_of_memory());
		std::ostringstream os;
		rep.print(os, term::colors(false));
		CHECK(os.str() == "Out of memory.\n");
	}
	SUBCASE("a printed line stays printed after an append") {
		std::ostringstream pending, os;
		rep.print_pending(pending, term::colors(false));
		diagnostics::report parent;
		parent.append(rep);
		parent.print(os, term::colors(false));
		CHECK(os.str().empty());
	}
	SUBCASE("a printed line of the parent does not hide an append") {
		diagnostics::report parent, child;
		parent.set_out_of_memory();
		std::ostringstream pending, os;
		parent.print_pending(pending, term::colors(false));
		child.set_out_of_memory();
		parent.append(child);
		parent.print(os, term::colors(false));
		CHECK(os.str() == "Out of memory.\n");
	}
	SUBCASE("a demotion after a print prints nothing again") {
		std::ostringstream pending, demoted, later;
		rep.print_pending(pending, term::colors(false));
		rep.demote_errors_to_warnings();
		rep.print(demoted, term::colors(false));
		CHECK(demoted.str().empty());
		rep.set_out_of_memory();
		rep.print(later, term::colors(false));
		CHECK(later.str() == "Out of memory.\n");
	}
	SUBCASE("a reset clears it") {
		rep.reset();
		CHECK_FALSE(rep.has_error());
		CHECK_FALSE(rep.out_of_memory());
	}
}

}
