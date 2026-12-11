// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <cstdint>
#include <cstdlib>
#include <fstream>
#ifdef __linux__
#	include <fcntl.h>
#endif

#include "measure.h"

namespace idni::measures {

// ---- current_rss_kb -------------------------------------------------------

[[maybe_unused]]
inline size_t current_rss_kb() {
#ifdef __linux__
	// A parse with counters reads the size up to three times, and the open
	// costs more than the read. A forked child can close the descriptor and
	// use its number again, so the child opens its own and closes none.
	struct statm_file {
		int fd = -1;
		pid_t pid = 0;
		~statm_file() { if (fd >= 0 && pid == getpid()) close(fd); }
	};
	thread_local statm_file f;
	if (const pid_t pid = getpid(); f.fd < 0 || f.pid != pid) {
		f.fd = open("/proc/self/statm", O_RDONLY | O_CLOEXEC);
		f.pid = pid;
	}
	if (f.fd < 0) return SIZE_MAX;
	char buf[128];
	const ssize_t got = pread(f.fd, buf, sizeof buf - 1, 0);
	if (got <= 0) return SIZE_MAX;
	buf[got] = '\0';
	char* total_end = nullptr;
	std::strtoull(buf, &total_end, 10);
	if (total_end == buf) return SIZE_MAX;
	char* rss_end = nullptr;
	const size_t rss_pages = std::strtoull(total_end, &rss_end, 10);
	if (rss_end == total_end) return SIZE_MAX;
	// sysconf returns long and -1 on error; a page size is positive.
	const long page_kb = sysconf(_SC_PAGESIZE);
	if (page_kb <= 0) return SIZE_MAX;
	static const size_t page_size_kb = static_cast<size_t>(page_kb) / 1024;
	return rss_pages * page_size_kb;
#elif defined(__APPLE__)
	task_vm_info_data_t vm_info;
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if (task_info(mach_task_self(), TASK_VM_INFO,
			(task_info_t)&vm_info, &count) != KERN_SUCCESS)
		return SIZE_MAX;
	return static_cast<size_t>(vm_info.phys_footprint / 1024);
#elif defined(_WIN32)
	HANDLE hProcess = GetCurrentProcess();
	PROCESS_MEMORY_COUNTERS pmc;
	pmc.cb = sizeof(pmc);
	if (GetProcessMemoryInfo(hProcess, &pmc, sizeof(pmc)))
		return static_cast<size_t>(pmc.WorkingSetSize / 1024);
	return SIZE_MAX;
#else
	return SIZE_MAX;
#endif
}

// ---- peak_rss_kb ----------------------------------------------------------

[[maybe_unused]]
inline size_t peak_rss_kb() {
#if defined(__linux__)
	struct rusage ru;
	if (getrusage(RUSAGE_SELF, &ru) != 0) return SIZE_MAX;
	return static_cast<size_t>(ru.ru_maxrss);
#elif defined(__APPLE__)
	struct rusage ru;
	if (getrusage(RUSAGE_SELF, &ru) != 0) return SIZE_MAX;
	return static_cast<size_t>(ru.ru_maxrss / 1024);
#elif defined(_WIN32)
	HANDLE hProcess = GetCurrentProcess();
	PROCESS_MEMORY_COUNTERS pmc;
	pmc.cb = sizeof(pmc);
	if (GetProcessMemoryInfo(hProcess, &pmc, sizeof(pmc)))
		return static_cast<size_t>(pmc.PeakWorkingSetSize / 1024);
	return SIZE_MAX;
#else
	return SIZE_MAX;
#endif
}

// ---- detail clock tags ----------------------------------------------------

inline auto cpu_clock_tag::now() -> clock_t {
	return clock();
}

inline auto cpu_clock_tag::ms_between(clock_t a, clock_t b) -> double {
	return (double(b - a) / CLOCKS_PER_SEC) * 1000;
}

inline auto steady_clock_tag::now() -> std::chrono::steady_clock::time_point {
	return std::chrono::steady_clock::now();
}

inline auto steady_clock_tag::ms_between(
	std::chrono::steady_clock::time_point a,
	std::chrono::steady_clock::time_point b) -> double
{
	return std::chrono::duration<double, std::milli>(b - a).count();
}

// ---- basic_timer ----------------------------------------------------------

template <typename ClockTag>
basic_timer<ClockTag>::basic_timer(bool silent) : silent_(silent) { }

template <typename ClockTag>
void basic_timer<ClockTag>::start() {
	if (started_) return;
	started_    = true;
	paused_     = false;
	ms_         = 0;
	start_time_ = ClockTag::now();
}

template <typename ClockTag>
double basic_timer<ClockTag>::pause() {
	if (!started_ || paused_) return ms_;
	ms_ += ClockTag::ms_between(start_time_, ClockTag::now());
	paused_ = true;
	return ms_;
}

template <typename ClockTag>
double basic_timer<ClockTag>::unpause() {
	if (!started_) { start(); return 0; }
	if (!paused_)  return 0;
	paused_     = false;
	start_time_ = ClockTag::now();
	return 0;
}

template <typename ClockTag>
double basic_timer<ClockTag>::stop() {
	if (!started_) return ms_;
	if (!paused_) pause();
	started_ = false;
	paused_  = false;
	return ms_;
}

template <typename ClockTag>
double basic_timer<ClockTag>::get() const {
	if (!started_ || paused_) return ms_;
	return ms_ + ClockTag::ms_between(start_time_, ClockTag::now());
}

template <typename ClockTag>
double basic_timer<ClockTag>::restart() {
	double prev = stop();
	start();
	return prev;
}

template <typename ClockTag>
basic_timer<ClockTag>::~basic_timer() { stop(); }

// ---- timer helpers --------------------------------------------------------

[[maybe_unused]]
inline void start_timer(const std::string& name, bool silent) {
	if (timers.find(name) == timers.end()) timers[name] = timer(silent);
	timers[name].start();
}

[[maybe_unused]]
inline void restart_timer(const std::string& name) {
	if (timers.find(name) != timers.end()) timers[name].restart();
}

[[maybe_unused]]
inline void pause_timer(const std::string& name) {
	if (timers.find(name) != timers.end()) timers[name].pause();
}

[[maybe_unused]]
inline void unpause_timer(const std::string& name) {
	if (timers.find(name) != timers.end()) timers[name].unpause();
}

[[maybe_unused]]
inline double get_timer(const std::string& name) {
	return (timers.find(name) != timers.end()) ? timers[name].get() : 0;
}

[[maybe_unused]]
inline void stop_timer(const std::string& name) {
	if (timers.find(name) != timers.end()) timers[name].stop();
}

[[maybe_unused]]
inline void print_timer(const std::string& name) {
	if (timers.find(name) != timers.end() && !timers[name].silent_)
		std::cout << std::fixed << std::setprecision(2)
			<< name << " time: " << timers[name].get() << " ms\n";
}

[[maybe_unused]]
inline void remove_timer(const std::string& name) {
	if (timers.find(name) != timers.end()) timers.erase(name);
}

[[maybe_unused]]
inline void remove_all_timers() { timers.clear(); }

// ---- counter helpers ------------------------------------------------------

[[maybe_unused]]
inline size_t increase_counter(const std::string& name) {
	if (counters.find(name) == counters.end()) counters[name] = 0;
	return ++counters[name];
}

[[maybe_unused]]
inline size_t get_counter(const std::string& name) {
	auto it = counters.find(name);
	return it == counters.end() ? 0 : it->second;
}

[[maybe_unused]]
inline void remove_counter(const std::string& name) {
	if (counters.find(name) != counters.end()) counters.erase(name);
}

[[maybe_unused]]
inline void remove_all_counters() { counters.clear(); }

// ---- rule counter helpers -------------------------------------------------

template<typename node_t>
[[maybe_unused]]
inline size_t increase_rule_counter(const rule<node_t>& r) {
	if (rule_counters<node_t>.find(r) == rule_counters<node_t>.end()) rule_counters<node_t>[r] = 0;
	return ++rule_counters<node_t>[r];
}

template<typename node_t>
[[maybe_unused]]
inline size_t get_rule_counter(const rule<node_t>& r) {
	auto it = rule_counters<node_t>.find(r);
	return it == rule_counters<node_t>.end() ? 0 : it->second;
}

template<typename node_t>
[[maybe_unused]]
inline void remove_rule_counter(const rule<node_t>& r) {
	if (rule_counters<node_t>.find(r) != rule_counters<node_t>.end()) rule_counters<node_t>.erase(r);
}

template<typename node_t>
[[maybe_unused]]
inline void remove_all_rule_counters() { rule_counters<node_t>.clear(); }

// ---- rule hit helpers -----------------------------------------------------

template<typename node_t>
[[maybe_unused]]
inline size_t increase_rule_hit(const rule<node_t>& r) {
	if (rule_hits<node_t>.find(r) == rule_hits<node_t>.end()) rule_hits<node_t>[r] = 0;
	return ++rule_hits<node_t>[r];
}

template<typename node_t>
[[maybe_unused]]
inline size_t get_rule_hit(const rule<node_t>& r) {
	auto it = rule_hits<node_t>.find(r);
	return it == rule_hits<node_t>.end() ? 0 : it->second;
}

template<typename node_t>
[[maybe_unused]]
inline void remove_rule_hit(const rule<node_t>& r) {
	if (rule_hits<node_t>.find(r) != rule_hits<node_t>.end()) rule_hits<node_t>.erase(r);
}

template<typename node_t>
[[maybe_unused]]
inline void remove_all_rule_hits() { rule_hits<node_t>.clear(); }

// ---- remove_all -----------------------------------------------------------

template<typename node_t>
[[maybe_unused]]
inline void remove_all() {
	remove_all_timers();
	remove_all_counters();
	remove_all_rule_counters<node_t>();
	remove_all_rule_hits<node_t>();
}

} // namespace idni::measures
