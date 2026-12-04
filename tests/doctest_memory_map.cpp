// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "failing_new.h"
#include "format/json/json.h"
#include "utility/filesystem.h"
#include "utility/memory_map.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <new>
#include <string>

using namespace idni;
using code = diagnostics::code;

namespace {

namespace sfs = std::filesystem;

struct temp_folder {
	sfs::path dir;
	explicit temp_folder(const std::string& name) {
		std::error_code ec;
		dir = sfs::current_path(ec) / name;
		sfs::remove_all(dir, ec);
		sfs::create_directory(dir, ec);
	}
	~temp_folder() { std::error_code ec; sfs::remove_all(dir, ec); }
	fs::path file(const std::string& name) const {
		return fs::to_path((dir / name).string());
	}
};

// a test log that ends in a hang names the case
void case_line(const char* name) {
	std::fprintf(stderr, "case: %s\n", name);
	std::fflush(stderr);
}

} // namespace

TEST_SUITE("fs::memory_map") {

TEST_CASE("a second close gives false and no report entry") {
	case_line("a second close gives false and no report entry");
	temp_folder t("doctest_memory_map_close.tmp");
	const fs::path p = t.file("data.bin");
	REQUIRE(fs::write(p, "x").has_value());
	fs::memory_map mm(p, 0, fs::MMAP_READ, true, true);
	REQUIRE(mm.close().has_value());
	CHECK_FALSE(*mm.close());
	CHECK(mm.report().nodes().empty());
}

TEST_CASE("a read map syncs and closes, and a write map flushes its data") {
	case_line("a read map syncs and closes, and a write map flushes its data");
	temp_folder t("doctest_memory_map_sync.tmp");
	const fs::path p = t.file("data.bin");
	REQUIRE(fs::write(p, "ab").has_value());
	{
		fs::memory_map mm(p, 0, fs::MMAP_READ, true, true);
		REQUIRE(mm.data() != nullptr);
		CHECK(mm.sync().has_value());
		CHECK(mm.close().has_value());
		CHECK_FALSE(mm.has_error());
	}
	{
		fs::memory_map mm(p, 2, fs::MMAP_WRITE, true, true);
		REQUIRE(mm.data() != nullptr);
		static_cast<char*>(mm.data())[0] = 'x';
		CHECK(mm.sync().has_value());
		CHECK(mm.close().has_value());
		CHECK_FALSE(mm.has_error());
	}
	auto text = fs::read(p);
	REQUIRE(text.has_value());
	CHECK(text.value() == "xb");
}

TEST_CASE("the destructor of a closed map allocates nothing") {
	case_line("the destructor of a closed map allocates nothing");
	count_new = true;
	new_calls = 0;
	{ fs::memory_map mm; }
	count_new = false;
	CHECK(new_calls.load() == 0);
}

TEST_CASE("the destructor of an open map allocates nothing") {
	case_line("the destructor of an open map allocates nothing");
	temp_folder t("doctest_memory_map_release.tmp");
	const fs::path p = t.file("data.bin");
	REQUIRE(fs::write(p, "xy").has_value());
	count_new = true;
	new_calls = 0;
	{
		fs::memory_map mm(p, 0, fs::MMAP_READ, true, true);
		new_calls = 0;
	}
	count_new = false;
	CHECK(new_calls.load() == 0);
}

TEST_CASE("the destructor allocates nothing when the temporary file is already deleted") {
	case_line("the destructor allocates nothing when the temporary file is already deleted");
	new_calls = 0;
	{
		fs::memory_map mm({}, 2, fs::MMAP_WRITE, true, true);
		REQUIRE(mm.data() != nullptr);
		REQUIRE(fs::unlink(mm.file_name()).has_value());
		count_new = true;
		new_calls = 0;
	}
	count_new = false;
	CHECK(new_calls.load() == 0);
}

TEST_CASE("each failed allocation of a JSON read gives out_of_memory") {
	case_line("each failed allocation of a JSON read gives out_of_memory");
	using format::json::tree;
	// about four times the longest known sweep, so a loop fails with its counts
	constexpr std::size_t bound = 24000;
	std::size_t last_calls = 0;
	sweep_line("JSON sweep start", 0, 0);
	// doctest writes through std::cout, and unitbuf sends each write at once
	std::cout << std::unitbuf;
	std::cout.flush();
	for (std::size_t nth = 1; ; ++nth) {
		CAPTURE(nth);
		if (nth > bound) FAIL(sweep_stop("JSON sweep", nth, last_calls));
		// one line for each step, so a hang names its nth
		sweep_line("JSON sweep step", nth, last_calls);
		bool escaped = false;
		bool success = false;
		bool oom = false;
		tref value = nullptr;
		std::size_t calls = 0;
		try {
			allocation_scope allocations(nth);
			auto r = tree::get(R"({"key":[42,true,"value"]})");
			calls = new_calls;
			success = r.has_value();
			if (success) value = r.value();
			oom = r.report().first_error_code() == code::out_of_memory;
		} catch (const std::bad_alloc&) {
			escaped = true;
		}
		last_calls = calls;
		REQUIRE_FALSE(escaped);
		if (calls < nth) {
			sweep_line("JSON sweep end", nth, calls);
			std::printf("JSON allocation sweep: %zu failures, success after %zu allocations\n",
				nth - 1, calls);
			REQUIRE(success);
			CHECK(tree::get(value).to_str() == R"({"key":[42,true,"value"]})");
			break;
		}
		REQUIRE_FALSE(success);
		REQUIRE(oom);
	}
}

TEST_CASE("the destructor of a closed map survives operator new failure") {
	case_line("the destructor of a closed map survives operator new failure");
	fail_on_new = true;
	{ fs::memory_map mm; }
	fail_on_new = false;
}

TEST_CASE("a failed copy of a report gives no target key a source text") {
	case_line("a failed copy of a report gives no target key a source text");
	diagnostics::report source;
	source.intern_dynamic("a first string of the source");
	source.intern_dynamic("a second string of the source");
	bool copied = false;
	for (std::size_t nth = 1; nth <= 100 && !copied; ++nth) {
		CAPTURE(nth);
		diagnostics::report target;
		target.intern_dynamic("a string of the target");
		try {
			allocation_scope allocations(nth);
			target = source;
			copied = true;
		} catch (const std::bad_alloc&) {}
		if (copied) break;
		const auto key = target.intern_dynamic("a string of the target");
		CHECK(target.str(key) != "a first string of the source");
		CHECK(target.str(key) != "a second string of the source");
	}
	CHECK(copied);
}

}
