// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "quiet_doctest.h"
#include "failing_new.h"
#include "format/json/json.h"
#include "grammar_inspector.h"
#include "utility/filesystem.h"
#include "utility/memory_map.h"
#include "process_state.h"
#include "fixtures/range_test_parser.generated.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <new>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

// A WebAssembly build with no pthreads cannot start a std::thread.
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#	define MEMORY_MAP_THREADS_TEST 1
#	include <thread>
#endif

#ifdef _WIN32
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <windows.h>
#include <dbghelp.h>
#endif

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

#ifdef MEMORY_MAP_THREADS_TEST
// A thread case still runs under the thread sanitizer, with no failure.
void thread_sanitizer_line() {
	if (idni::testing::skip_under_thread_sanitizer)
		MESSAGE(std::string("no allocation fails under the thread sanitizer"));
}
#endif

#ifdef _WIN32
// A hang on Windows ends with no crash line, so a watchdog prints the stack.
struct sweep_watchdog {
	std::atomic<std::size_t> nth{ 0 };
	std::atomic<bool> stop{ false };
	HANDLE process = GetCurrentProcess();
	HANDLE main = nullptr;
	DWORD64 program = 0;
	std::thread thread;

	sweep_watchdog() {
		DuplicateHandle(process, GetCurrentThread(), process, &main, 0, FALSE,
			DUPLICATE_SAME_ACCESS);
		// the raw frames name an offset in the program, which needs no symbols
		program = static_cast<DWORD64>(
			reinterpret_cast<std::uintptr_t>(GetModuleHandle(nullptr)));
		SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
		SymInitialize(process, nullptr, TRUE);
		thread = std::thread([this] { watch(); });
	}
	~sweep_watchdog() {
		stop = true;
		thread.join();
		SymCleanup(process);
		CloseHandle(main);
	}
	sweep_watchdog(const sweep_watchdog&) = delete;
	sweep_watchdog& operator=(const sweep_watchdog&) = delete;

	// The loop allocates nothing, so it changes no count of the sweep.
	void watch() {
		std::size_t seen = nth.load();
		auto since = std::chrono::steady_clock::now();
		while (!stop) {
			Sleep(100);
			const auto now = std::chrono::steady_clock::now();
			if (const std::size_t n = nth.load(); n != seen)
				seen = n, since = now;
			else if (now - since >= std::chrono::seconds(20))
				print_stack_and_end(seen);
		}
	}

	static void line(const char* text) {
		DWORD written = 0;
		WriteFile(GetStdHandle(STD_ERROR_HANDLE), text,
			static_cast<DWORD>(std::strlen(text)), &written, nullptr);
	}

	static constexpr std::size_t max_frames = 64;

	// a hand-made line needs no locale and no heap of the C runtime
	void raw_line(std::size_t i, DWORD64 pc) const {
		char text[96];
		std::size_t n = 0;
		auto put = [&](const char* s) { while (*s) text[n++] = *s++; };
		auto number = [&](DWORD64 v, unsigned base) {
			char digits[24];
			std::size_t k = 0;
			do digits[k++] = "0123456789abcdef"[v % base];
			while ((v /= base) != 0);
			while (k != 0) text[n++] = digits[--k];
		};
		put("frame ");
		number(i, 10);
		put(": pc 0x");
		number(pc, 16);
		put(pc >= program ? ", program+0x" : ", program-0x");
		number(pc >= program ? pc - program : program - pc, 16);
		put("\n");
		DWORD written = 0;
		WriteFile(GetStdHandle(STD_ERROR_HANDLE), text, static_cast<DWORD>(n),
			&written, nullptr);
	}

	// While the main thread is stopped, take no lock that it can hold.
	std::size_t walk(CONTEXT& context, DWORD64 (&pcs)[max_frames]) {
		std::size_t count = 0;
#if defined(_M_X64) || defined(__x86_64__) || defined(_M_ARM64) \
	|| defined(__aarch64__)
#if defined(_M_ARM64) || defined(__aarch64__)
		DWORD64& pc = context.Pc;
#else
		DWORD64& pc = context.Rip;
#endif
		while (count != max_frames && pc != 0) {
			const DWORD64 at = pc;
			// a line goes out before the unwind, so a fault keeps it
			raw_line(count, at);
			pcs[count++] = at;
			DWORD64 image = 0;
			// the unwind tables of the images need no allocation
			auto* entry = RtlLookupFunctionEntry(at, &image, nullptr);
			if (entry) {
				PVOID data = nullptr;
				DWORD64 frame = 0;
				RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, at, entry, &context,
					&data, &frame, nullptr);
			} else if (count == 1) {
				// a leaf function returns through Lr or the top of the stack
#if defined(_M_ARM64) || defined(__aarch64__)
				pc = context.Lr;
#else
				pc = *reinterpret_cast<const DWORD64*>(
					static_cast<std::uintptr_t>(context.Rsp));
				context.Rsp += 8;
#endif
			} else {
				// only frame 0 can be a leaf, so this frame ends the walk
				break;
			}
			if (pc == at) break;
		}
#else
		// x86 has no unwind tables, so this walk can still wait for a lock
		STACKFRAME64 frame{};
		frame.AddrPC.Offset = context.Eip;
		frame.AddrFrame.Offset = context.Ebp;
		frame.AddrStack.Offset = context.Esp;
		frame.AddrPC.Mode = AddrModeFlat;
		frame.AddrFrame.Mode = AddrModeFlat;
		frame.AddrStack.Mode = AddrModeFlat;
		while (count != max_frames && StackWalk64(IMAGE_FILE_MACHINE_I386,
			process, main, &frame, &context, nullptr,
			SymFunctionTableAccess64, SymGetModuleBase64, nullptr)
			&& frame.AddrPC.Offset != 0)
		{
			raw_line(count, frame.AddrPC.Offset);
			pcs[count++] = frame.AddrPC.Offset;
		}
#endif
		return count;
	}

	[[noreturn]] void print_stack_and_end(std::size_t step) {
		char text[1024];
		std::snprintf(text, sizeof(text),
			"watchdog: JSON sweep step %zu stopped for 20 s, its stack:\n",
			step);
		line(text);
		DWORD64 pcs[max_frames] = {};
		SuspendThread(main);
		CONTEXT context{};
		context.ContextFlags = CONTEXT_FULL;
		const std::size_t count = GetThreadContext(main, &context)
			? walk(context, pcs) : 0;
		ResumeThread(main);
		for (std::size_t i = 0; i != count; ++i) {
			const DWORD64 pc = pcs[i];
			const DWORD64 base = SymGetModuleBase64(process, pc);
			char path[MAX_PATH] = "?";
			if (base) GetModuleFileNameA(reinterpret_cast<HMODULE>(
				static_cast<std::uintptr_t>(base)), path, MAX_PATH);
			const char* slash = std::strrchr(path, '\\');
			const char* module = slash ? slash + 1 : path;
			alignas(SYMBOL_INFO) unsigned char storage[
				sizeof(SYMBOL_INFO) + 512] = {};
			auto* symbol = reinterpret_cast<SYMBOL_INFO*>(storage);
			symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
			symbol->MaxNameLen = 512;
			DWORD64 offset = 0;
			IMAGEHLP_LINE64 source{};
			source.SizeOfStruct = sizeof(source);
			DWORD column = 0;
			if (!SymFromAddr(process, pc, &offset, symbol))
				std::snprintf(text, sizeof(text), "frame %zu: %s+0x%llx\n", i,
					module, static_cast<unsigned long long>(pc - base));
			else if (SymGetLineFromAddr64(process, pc, &column, &source))
				std::snprintf(text, sizeof(text), "frame %zu: %s %s %s:%lu\n",
					i, module, symbol->Name, source.FileName,
					static_cast<unsigned long>(source.LineNumber));
			else std::snprintf(text, sizeof(text), "frame %zu: %s %s+0x%llx\n",
				i, module, symbol->Name,
				static_cast<unsigned long long>(offset));
			line(text);
		}
		TerminateProcess(process, 3);
		std::abort();
	}
};
#endif

} // namespace

// A slow case names its own suite, because each suite is an own ctest entry.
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
	CHECK_FALSE(mm.report().has_warning());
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

TEST_CASE("the destructor of a closed map allocates nothing"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("the destructor of a closed map allocates nothing");
	count_new = true;
	new_calls = 0;
	{ fs::memory_map mm; }
	count_new = false;
	CHECK(new_calls.load() == 0);
}

TEST_CASE("the destructor of an open map allocates nothing"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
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

TEST_CASE("the destructor allocates nothing when the temporary file is already deleted"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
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

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
// about four times the longest known sweep, so a loop fails with its counts
constexpr std::size_t map_sweep_bound = 100;

TEST_CASE("a failed allocation of close never closes the file of another owner"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("a failed allocation of close never closes the file of another owner");
	temp_folder t("doctest_memory_map_close_twice.tmp");
	const fs::path p = t.file("data.bin");
	REQUIRE(fs::write(p, "xy").has_value());
	std::size_t last_calls = 0;
	for (std::size_t nth = 1; ; ++nth) {
		CAPTURE(nth);
		if (nth > map_sweep_bound)
			FAIL(sweep_stop("close sweep", nth, last_calls));
		// the system gives the lowest free number to each open
		const int number = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
		REQUIRE(number >= 0);
		REQUIRE(::close(number) == 0);
		std::optional<fs::memory_map> mm;
		mm.emplace(p, 0, fs::MMAP_READ, true, false);
		// the close of the map fails on a number that is closed
		REQUIRE(::close(number) == 0);
		std::size_t calls = 0;
		bool success = false;
		try {
			allocation_scope allocations(nth);
			success = mm->close().has_value();
			calls = new_calls;
		} catch (const std::bad_alloc&) {
			calls = nth;
		}
		last_calls = calls;
		CHECK_FALSE(success);
		const int other = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
		REQUIRE(other == number);
		mm.reset();
		REQUIRE(::fcntl(other, F_GETFD) != -1);
		REQUIRE(::close(other) == 0);
		if (calls < nth) {
			sweep_line("close sweep end", nth, calls);
			CHECK(nth > 1);
			break;
		}
	}
}

enum class map_fault { none, resize, map };

// Fails each allocation of @p make in turn. @p make gives true on success.
// No step leaves a descriptor or a file in @p dir, also after @p again, which
// runs with no failure.
template <typename F, typename G = void (*)()>
void map_open_sweep(const char* name, const sfs::path& dir, map_fault fault,
	F make, G again = [] {})
{
	const std::size_t open_before = open_descriptors();
	std::size_t last_calls = 0;
	for (std::size_t nth = 1; ; ++nth) {
		CAPTURE(nth);
		if (nth > map_sweep_bound) FAIL(sweep_stop(name, nth, last_calls));
		std::size_t calls = 0;
		bool success = false;
		{
			// a file over the limit makes the resize fail after the open
			std::optional<file_size_limit> limit;
			if (fault == map_fault::resize) limit.emplace(rlim_t{ 3 });
			try {
				allocation_scope allocations(nth);
				success = make();
				calls = new_calls;
			} catch (const std::bad_alloc&) {
				calls = nth;
			}
		}
		last_calls = calls;
		CHECK(open_descriptors() == open_before);
		REQUIRE(sfs::is_empty(dir));
		again();
		CHECK(open_descriptors() == open_before);
		REQUIRE(sfs::is_empty(dir));
		if (calls < nth) {
			sweep_line(name, nth, calls);
			CHECK(nth > 1);
			CHECK(success == (fault == map_fault::none));
			break;
		}
	}
}

TEST_CASE("no failed allocation of a new map leaves a file or a descriptor"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("no failed allocation of a new map leaves a file or a descriptor");
	temp_folder t("doctest_memory_map_new_fails.tmp");
	const temp_dir_variable variable(t.dir);
	auto temporary = [] {
		fs::memory_map mm({}, 64, fs::MMAP_WRITE);
		return mm.data() != nullptr;
	};
	map_open_sweep("temporary map sweep", t.dir, map_fault::none, temporary);
	map_open_sweep("failing resize sweep", t.dir, map_fault::resize, temporary);
	// a folder opens for a read, and the system refuses to map it
	map_open_sweep("failing map sweep", t.dir, map_fault::map, [&t] {
		fs::memory_map mm(t.dir.native(), 1, fs::MMAP_READ);
		return mm.data() != nullptr;
	});
}

TEST_CASE("no failed allocation of open leaves a file or a descriptor in a closed map"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("no failed allocation of open leaves a file or a descriptor in a closed map");
	temp_folder t("doctest_memory_map_open_fails.tmp");
	const temp_dir_variable variable(t.dir);
	std::optional<fs::memory_map> mm;
	map_open_sweep("failing open sweep", t.dir, map_fault::resize, [&mm] {
		// the map of the last step lives until here
		mm.emplace(fs::path{}, 64, fs::MMAP_WRITE, false, false);
		return mm->open().has_value();
	});
}

TEST_CASE("a second open after a failed allocation of open leaves no file or descriptor"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("a second open after a failed allocation of open leaves no file or descriptor");
	temp_folder t("doctest_memory_map_open_again.tmp");
	const temp_dir_variable variable(t.dir);
	std::optional<fs::memory_map> mm;
	map_open_sweep("second open sweep", t.dir, map_fault::resize, [&mm] {
		mm.emplace(fs::path{}, 64, fs::MMAP_WRITE, false, false);
		return mm->open().has_value();
	}, [&mm, &t] {
		CHECK(mm->file_name().empty());
		REQUIRE(mm->open().has_value());
		CHECK(sfs::path(mm->file_name()).parent_path() == t.dir);
		CHECK_FALSE(sfs::is_empty(t.dir));
		CHECK(mm->close().has_value());
	});
}
#endif

static void json_read_sweep() {
	using format::json::tree;
	// about four times the longest known sweep, so a loop fails with its counts
	constexpr std::size_t bound = 24000;
	std::size_t last_calls = 0;
	// a cold read computes the regular analysis, so the sweep tests a warm read
	REQUIRE(tree::get(R"({"key":[42,true,"value"]})").has_value());
	sweep_line("JSON sweep start", 0, 0);
	// doctest writes through std::cout, and unitbuf sends each write at once
	std::cout << std::unitbuf;
	std::cout.flush();
#ifdef _WIN32
	sweep_watchdog watchdog;
#endif
	for (std::size_t nth = 1; ; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
#ifdef _WIN32
		watchdog.nth = nth;
#endif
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

TEST_CASE("each failed allocation of a JSON read gives out_of_memory"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("each failed allocation of a JSON read gives out_of_memory");
	json_read_sweep();
}

// The text of a regular analysis, so two analyses compare as strings.
std::string analysis_text(const regular_info<char32_t>& ri) {
	std::ostringstream os;
	auto sets = [&](const regular::char_set& s) {
		for (const auto& [lo, hi] : s.ranges) os << ' ' << lo << '-' << hi;
		os << (s.edge ? " edge" : "");
	};
	os << "nodes " << ri.store.size() << '\n';
	for (size_t n : ri.reachable) os << "reachable " << n << '\n';
	for (const auto& [n, e] : ri.exprs)
		os << "expr " << n << ' ' << ri.store.show(e) << '\n';
	for (const auto& [n, r] : ri.reasons) os << "reason " << n << ' ' << r << '\n';
	for (const auto& [n, refs] : ri.predicted) {
		os << "predicted " << n;
		for (size_t m : refs) os << ' ' << m;
		os << '\n';
	}
	for (size_t n : ri.longest) os << "longest " << n << '\n';
	for (const auto& [n, r] : ri.all_ends) os << "all ends " << n << ' ' << r << '\n';
	for (const auto& [n, s] : ri.undecided) {
		os << "undecided " << n << " follow";
		sets(s.first);
		os << " both";
		sets(s.second);
		os << '\n';
	}
	return os.str();
}

TEST_CASE("a failed allocation in a regular analysis keeps no partial analysis"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("a failed allocation in a regular analysis keeps no partial analysis");
	const std::string clean = analysis_text(
		json_parser_data::make_grammar()->regular());
	std::size_t total = 0;
	{
		auto g = json_parser_data::make_grammar();
		allocation_scope count(0);
		(void)g->regular();
		total = new_calls;
	}
	constexpr std::size_t points = 10;
	REQUIRE(total > points);
	for (std::size_t k = 1; k <= points; ++k) {
		const std::size_t nth = total * k / (points + 1);
		INFO((std::string("nth=") + std::to_string(nth) + " of "
			+ std::to_string(total)));
		auto g = json_parser_data::make_grammar();
		bool failed = false;
		try {
			allocation_scope allocations(nth);
			(void)g->regular();
		} catch (const std::bad_alloc&) {
			failed = true;
		}
		CHECK(failed);
		CHECK_FALSE(grammar_inspector<char, char32_t>(*g).has_regular());
		CHECK(analysis_text(g->regular()) == clean);
	}
}

TEST_CASE("an adopted regular analysis equals the analysis of its prototype") {
	case_line("an adopted regular analysis equals the analysis of its prototype");
	auto prototype = json_parser_data::make_grammar();
	const std::string clean = analysis_text(prototype->regular());
	REQUIRE_FALSE(prototype->regular().exprs.empty());
	auto g = json_parser_data::make_grammar();
	g->adopt_regular(*prototype);
	REQUIRE(grammar_inspector<char, char32_t>(*g).has_regular());
	CHECK(analysis_text(g->regular()) == clean);
	// the grammar of a thread adopts the analysis of the static prototype
	auto t = json_parser_data::make_thread_grammar();
	REQUIRE(grammar_inspector<char, char32_t>(*t).has_regular());
	CHECK(analysis_text(t->regular()) == clean);
}

// A read of the range reader, so a failed allocation gives out_of_memory.
diagnostics::result<bool> range_read() {
	return diagnostics::guarded<bool>([] {
		diagnostics::result<bool> R;
		auto r = range_test_parser::thread_instance().parse("A", 1);
		R.append(std::move(r.report()));
		if (!r.found) return R;
		return std::move(R).with_value(true);
	}, code::internal_error, diagnostics::code_name(code::internal_error));
}

// No other case may use the range reader, so its prototype is cold here.
TEST_CASE("each failed allocation in the first start of a reader gives out_of_memory"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("each failed allocation in the first start of a reader gives out_of_memory");
	// the reader data is warm, so the count is that of the prototype
	(void)range_test_parser_data::make_grammar()->regular();
	std::size_t total = 0;
	{
		allocation_scope count(0);
		auto g = range_test_parser_data::make_grammar();
		(void)g->regular();
		total = new_calls;
	}
	std::printf("range reader start: %zu allocations\n", total);
	constexpr std::size_t points = 10;
	REQUIRE(total > points);
	// a read with no scope starts the prototype, so it comes after the points
	for (std::size_t k = 1; k <= points; ++k) {
		const std::size_t nth = total * k / (points + 1);
		std::printf("range reader start: nth %zu of %zu\n", nth, total);
		INFO((std::string("nth=") + std::to_string(nth) + " of "
			+ std::to_string(total)));
		bool escaped = false;
		bool oom = false;
		try {
			allocation_scope allocations(nth);
			oom = range_read().report().first_error_code()
				== code::out_of_memory;
		} catch (const std::bad_alloc&) {
			escaped = true;
		}
		REQUIRE_FALSE(escaped);
		CHECK(oom);
	}
	CHECK(range_read().has_value());
	CHECK(grammar_inspector<char, char32_t>(
		*range_test_parser_data::make_thread_grammar()).has_regular());
}

TEST_CASE("each failed allocation of a JSON syntax error gives out_of_memory"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	using format::json::tree;
	for (std::size_t nth = 1; ; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		bool escaped = false;
		code first = code::unknown;
		std::size_t calls = 0;
		try {
			allocation_scope allocations(nth);
			auto r = tree::get(R"({"key":[42,tru]})");
			calls = new_calls;
			first = r.report().first_error_code();
		} catch (const std::bad_alloc&) {
			escaped = true;
		}
		REQUIRE_FALSE(escaped);
		if (calls < nth) {
			CHECK(first == code::parse_error);
			break;
		}
		REQUIRE(first == code::out_of_memory);
	}
}

TEST_CASE("each failed allocation in a regular store keeps its tables valid"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("each failed allocation in a regular store keeps its tables valid");
	using store = regular::store<char32_t>;
	std::u32string word;
	for (char32_t c = 1; c <= 200; ++c) word += c;
	// 200 new sets, and a DFA with a new state for each character
	auto longest = [&word](store& rs) {
		return rs.automaton(rs.word(word)).longest(word, 0);
	};
	auto states = [&word](store& rs) {
		return rs.automaton(rs.word(word)).states();
	};
	store clean;
	REQUIRE(longest(clean) == word.size());
	const std::size_t nodes = clean.size(), clean_states = states(clean);
	REQUIRE(clean_states > word.size());
	std::size_t nth = 1;
	for (bool failed = true; failed; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		store rs;
		std::size_t calls = 0;
		failed = false;
		try {
			allocation_scope allocations(nth);
			(void)longest(rs);
			store copy(rs);
			calls = new_calls;
		} catch (const std::bad_alloc&) {
			failed = true;
		}
		// a success with a failed allocation would hide a fault
		if (!failed) REQUIRE(calls < nth);
		// a node or a state that no table names makes the counts larger
		REQUIRE(longest(rs) == word.size());
		REQUIRE(rs.size() == nodes);
		REQUIRE(states(rs) == clean_states);
		store copy(rs);
		REQUIRE(longest(copy) == word.size());
		REQUIRE(copy.size() == nodes);
	}
	CHECK(nth > word.size());
}

TEST_CASE("the destructor of a closed map survives operator new failure"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("the destructor of a closed map survives operator new failure");
	fail_on_new = true;
	{ fs::memory_map mm; }
	fail_on_new = false;
}

TEST_CASE("a failed copy of a report gives no target key a source text"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("a failed copy of a report gives no target key a source text");
	diagnostics::report source;
	source.intern_dynamic("a first string of the source");
	source.intern_dynamic("a second string of the source");
	bool copied = false;
	for (std::size_t nth = 1; nth <= 100 && !copied; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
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

// The tree of a parse of the JSON parser p, or an empty text.
static std::string parsed_tree(json_parser& p, const std::string& doc) {
	auto r = p.parse(doc.data(), doc.size());
	if (!r.found) return {};
	return json_parser::tree::get(r.get_bintree()).print_to_str();
}

static const std::string move_doc = R"({"key":[42,true,"value"],"next":[null]})";

TEST_CASE("each failed allocation of a parser move gives a bad_alloc"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("each failed allocation of a parser move gives a bad_alloc");
	const auto g = json_parser_data::make_grammar();
	json_parser fresh(g);
	const std::string clean = parsed_tree(fresh, move_doc);
	REQUIRE(clean.size() > 0);
	std::size_t nth = 1;
	for (bool failed = true; failed; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		json_parser source(g);
		REQUIRE(parsed_tree(source, "[1]").size() > 0);
		std::optional<json_parser> target;
		std::size_t calls = 0;
		failed = false;
		try {
			allocation_scope allocations(nth);
			target.emplace(std::move(source));
			calls = new_calls;
		} catch (const std::bad_alloc&) {
			failed = true;
		}
		REQUIRE(target.has_value() != failed);
		if (failed) continue;
		// a success with a failed allocation would hide a fault
		REQUIRE(calls < nth);
		REQUIRE(parsed_tree(*target, move_doc) == clean);
	}
	std::printf("parser move: %zu failures\n", nth - 2);
	CHECK(nth > 2);
}

TEST_CASE("a parser moves after a failed parse and parses the same text"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("a parser moves after a failed parse and parses the same text");
	const auto g = json_parser_data::make_grammar();
	json_parser fresh(g);
	const std::string clean = parsed_tree(fresh, move_doc);
	REQUIRE(clean.size() > 0);
	std::size_t total = 0;
	{
		json_parser counted(g);
		allocation_scope count(0);
		(void)counted.parse(move_doc.data(), move_doc.size());
		total = new_calls;
	}
	constexpr std::size_t points = 40;
	REQUIRE(total > points);
	for (std::size_t k = 1; k <= points; ++k) {
		const std::size_t nth = total * k / (points + 1);
		INFO((std::string("nth=") + std::to_string(nth)));
		json_parser source(g);
		bool failed = false;
		try {
			allocation_scope allocations(nth);
			(void)source.parse(move_doc.data(), move_doc.size());
		} catch (const std::bad_alloc&) {
			failed = true;
		}
		REQUIRE(failed);
		json_parser target(std::move(source));
		REQUIRE(parsed_tree(target, move_doc) == clean);
	}
}

TEST_CASE("a failed move of a parser with bound options leaves no option bound"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("a failed move of a parser with bound options leaves no option bound");
	const auto g = json_parser_data::make_grammar();
	json_parser fresh(g);
	const std::string clean = parsed_tree(fresh, move_doc);
	std::size_t nth = 1;
	for (bool failed = true; failed; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		// the repository ends first, while the storage of the target lives
		std::optional<json_parser> target;
		options_repository repo;
		options_scope scope(repo);
		json_parser source(g);
		REQUIRE(source.bind_options().has_value());
		failed = false;
		try {
			allocation_scope allocations(nth);
			target.emplace(std::move(source));
		} catch (const std::bad_alloc&) {
			failed = true;
		}
		REQUIRE(target.has_value() != failed);
		// only the hook of a bound parser writes measure-scopes
		REQUIRE(repo.set_text("measure", "true").has_value());
		auto scopes = repo.get_text("measure-scopes");
		REQUIRE(scopes.has_value());
		REQUIRE((scopes.value() == "true") == !failed);
		if (!failed) REQUIRE(parsed_tree(*target, move_doc) == clean);
	}
	std::printf("move of a parser with bound options: %zu failures\n", nth - 2);
	CHECK(nth > 2);
}

static const char* const sweep_doc = R"({"key":[42,true,"value"]})";
static const char* const sweep_doc2 = R"({"next":true})";

// An empty text, or the first fault of the sweep. A thread other than the
// test thread cannot run a REQUIRE.
static std::string next_document_fault() {
	using format::json::tree;
	const char* doc = sweep_doc;
	const char* doc2 = sweep_doc2;
	for (std::size_t nth = 1; ; ++nth) {
		auto fault = [nth](const char* what,
			const diagnostics::result<tref>& r)
		{
			return std::string("nth=") + std::to_string(nth) + ": " + what
				+ ", first error "
				+ std::string(diagnostics::code_name(
					r.report().first_error_code()));
		};
		std::size_t calls = 0;
		diagnostics::result<tref> first;
		try {
			allocation_scope allocations(nth);
			first = tree::get(doc);
			calls = new_calls;
		} catch (const std::bad_alloc&) {
			return std::string("nth=") + std::to_string(nth)
				+ ": a bad_alloc escaped";
		}
		if (calls < nth) {
			if (!first.has_value())
				return fault("the read with no failed allocation failed",
					first);
		} else {
			if (first.has_value())
				return fault("the read with a failed allocation gave a value",
					first);
			if (first.report().first_error_code() != code::out_of_memory)
				return fault("the failed read gave no out_of_memory", first);
		}
		auto second = tree::get(doc2);
		if (!second.has_value())
			return fault("the next document failed", second);
		if (tree::get(second.value()).to_str() != doc2)
			return fault("the next document gave another text", second);
		if (calls < nth) return {};
	}
}

static void next_document_sweep() {
	CHECK(next_document_fault() == "");
}

#ifdef MEMORY_MAP_THREADS_TEST
// A new thread has a new reader, so the span parse of a string grows a chart
// with no spare room, and a moved row of a chart allocates.
TEST_CASE("each failed allocation of a JSON read on a new thread gives out_of_memory") {
	case_line("each failed allocation of a JSON read on a new thread gives out_of_memory");
	thread_sanitizer_line();
	using format::json::tree;
	const char* doc = R"(["a string of the reader",1])";
	for (std::size_t nth = 1; ; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		bool built = false;
		bool escaped = false;
		bool success = false;
		bool oom = false;
		std::size_t calls = 0;
		std::thread reader([&] {
			// the first read builds the grammar of the thread
			built = tree::get(doc).has_value();
			try {
				allocation_scope allocations(nth);
				auto r = tree::get(doc);
				calls = new_calls;
				success = r.has_value();
				oom = r.report().first_error_code() == code::out_of_memory;
			} catch (const std::bad_alloc&) {
				escaped = true;
			}
		});
		reader.join();
		REQUIRE(built);
		REQUIRE_FALSE(escaped);
		if (calls < nth) {
			REQUIRE(success);
			break;
		}
		REQUIRE_FALSE(success);
		REQUIRE(oom);
	}
}

// The tree of a parse that keeps each character of a string, or an empty text.
// The allocation nth of the parse fails, and 0 fails none.
static std::string character_tree(const std::string& doc, std::size_t nth = 0) {
	auto& p = json_parser::thread_instance();
	auto po = p.default_parse_options();
	// the shaping of the grammar keeps the children of a string
	po.build_shaping = &json_parser_data::grammar_options().shaping;
	auto r = [&] {
		allocation_scope allocations(nth);
		return p.parse(doc.data(), doc.size(), po);
	}();
	if (!r.found) return {};
	return json_parser::tree::get(r.get_bintree()).print_to_str();
}

// The first read has no string and no number, so the read of the many
// characters makes and grows the tables of the span build.
TEST_CASE("each failed allocation of a read of many characters still parses the same text"
	* doctest::test_suite("read of many characters")) {
	case_line("each failed allocation of a read of many characters still parses the same text");
	thread_sanitizer_line();
	const std::string doc =
		R"(["abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"])";
	const std::string clean = character_tree(doc);
	REQUIRE(clean.size() > doc.size());
	std::size_t nth = 1;
	for (bool failed = true; failed; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		bool built = false;
		std::size_t calls = 0;
		std::string swept, next;
		failed = false;
		std::thread reader([&] {
			built = !character_tree("[true]").empty();
			try {
				swept = character_tree(doc, nth);
				calls = new_calls;
			} catch (const std::bad_alloc&) {
				failed = true;
			}
			next = character_tree(doc);
		});
		reader.join();
		REQUIRE(built);
		// a success with a failed allocation would hide a fault
		if (!failed) {
			REQUIRE(calls < nth);
			REQUIRE(swept == clean);
		}
		REQUIRE(next == clean);
	}
	std::printf("read of many characters: %zu failures\n", nth - 2);
}

// A read of the item engine with the garbage collection on.
static diagnostics::result<tref> gc_read(const std::string& doc) {
	return diagnostics::guarded<tref>([&] {
		auto& p = json_parser::thread_instance();
		auto po = p.default_parse_options();
		po.enable_gc = true, po.lr0_states = false;
		diagnostics::result<tref> R;
		auto r = p.parse(doc.data(), doc.size(), po);
		R.append(std::move(r.report()));
		if (!r.found) return R;
		return std::move(R).with_value(r.get_bintree());
	}, code::internal_error, diagnostics::code_name(code::internal_error));
}

// The first read is short, so the tables of the collection grow in the sweep.
TEST_CASE("each failed allocation of a JSON read with gc on gives out_of_memory"
	* doctest::test_suite("read with gc on")) {
	case_line("each failed allocation of a JSON read with gc on gives out_of_memory");
	thread_sanitizer_line();
	const std::string doc =
		R"({"key":[42,-1.5e3,{"a string":"and one more \n string"}],"next":[true,null]})";
	auto text = [](const diagnostics::result<tref>& r) {
		return json_parser::tree::get(r.value()).print_to_str();
	};
	auto first = gc_read(doc);
	REQUIRE(first.has_value());
	const std::string clean = text(first);
	REQUIRE(clean.size() > doc.size());
	std::size_t nth = 1;
	for (bool failed = true; failed; ++nth) {
		INFO((std::string("nth=") + std::to_string(nth)));
		bool built = false;
		bool escaped = false;
		bool success = false;
		bool oom = false;
		std::size_t calls = 0;
		std::string swept, next;
		std::thread reader([&] {
			built = gc_read("[1]").has_value();
			try {
				auto r = [&] {
					allocation_scope allocations(nth);
					return gc_read(doc);
				}();
				calls = new_calls;
				success = r.has_value();
				oom = r.report().first_error_code() == code::out_of_memory;
				if (success) swept = text(r);
			} catch (const std::bad_alloc&) {
				escaped = true;
			}
			if (auto r = gc_read(doc); r.has_value()) next = text(r);
		});
		reader.join();
		REQUIRE(built);
		REQUIRE_FALSE(escaped);
		REQUIRE(next == clean);
		failed = calls >= nth;
		// a success with a failed allocation would hide a fault
		REQUIRE(success != failed);
		REQUIRE(oom == failed);
		if (success) REQUIRE(swept == clean);
	}
	std::printf("JSON read with gc on: %zu failures\n", nth - 2);
}
#endif

TEST_CASE("each failed allocation of a JSON read still parses the next document"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("each failed allocation of a JSON read still parses the next document");
	next_document_sweep();
}

#ifdef MEMORY_MAP_THREADS_TEST
// The expression nodes and the DFA states of the regular scan of the reader
// of this thread.
static std::pair<std::size_t, std::size_t> regular_counts() {
	auto& g = json_parser::thread_instance().get_grammar();
	auto& ri = g.regular(g.nt(json_parser::start));
	std::size_t states = 0;
	for (const auto& [nt, e] : ri.exprs)
		states += ri.store.automaton(e).states();
	return { ri.store.size(), states };
}

// A new thread has a new reader, so the sweep sees the same parser history
// in each run of the binary.
TEST_CASE("each failed allocation of a JSON read on a new thread still parses the next document") {
	case_line("each failed allocation of a JSON read on a new thread still parses the next document");
	thread_sanitizer_line();
	using format::json::tree;
	std::string fault;
	std::pair<std::size_t, std::size_t> swept, clean;
	std::thread reader([&] {
		fault = next_document_fault();
		swept = regular_counts();
	});
	reader.join();
	CHECK(fault == "");
	// a node or a state that no index names makes the swept counts larger
	bool read = false;
	std::thread once([&] {
		read = tree::get(sweep_doc).has_value()
			&& tree::get(sweep_doc2).has_value();
		clean = regular_counts();
	});
	once.join();
	CHECK(read);
	CHECK(swept.first == clean.first);
	CHECK(swept.second == clean.second);
}
#endif

// The JSON reader keeps one parser for all reads, so a later sweep sees the
// parser state that the earlier sweeps leave.
TEST_CASE("the JSON sweeps pass in turn on one parser"
	* doctest::skip(idni::testing::skip_under_thread_sanitizer)) {
	case_line("the JSON sweeps pass in turn on one parser");
	json_read_sweep();
	next_document_sweep();
}

}
