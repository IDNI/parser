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

static void json_read_sweep() {
	using format::json::tree;
	// about four times the longest known sweep, so a loop fails with its counts
	constexpr std::size_t bound = 24000;
	std::size_t last_calls = 0;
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

TEST_CASE("each failed allocation of a JSON read gives out_of_memory") {
	case_line("each failed allocation of a JSON read gives out_of_memory");
	json_read_sweep();
}

TEST_CASE("each failed allocation of a JSON syntax error gives out_of_memory") {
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
#endif

TEST_CASE("each failed allocation of a JSON read still parses the next document") {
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
TEST_CASE("the JSON sweeps pass in turn on one parser") {
	case_line("the JSON sweeps pass in turn on one parser");
	json_read_sweep();
	next_document_sweep();
}

}
