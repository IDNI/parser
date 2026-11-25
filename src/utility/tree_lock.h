// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__TREE_LOCK_H__
#define __IDNI__PARSER__UTILITY__TREE_LOCK_H__

#include <atomic>
#include <cstddef>
#include <shared_mutex>
#include <thread>
#ifdef DEBUG
#	include <algorithm>
#	include <cassert>
#	include <vector>
#endif

namespace idni {

// A shared mutex that serves a waiting writer before a new reader. A thread
// that holds the shared lock must not take it again: it deadlocks while a
// writer waits.
class tree_lock {
public:
	void lock() {
#ifdef DEBUG
		assert(!owns() && "tree_lock: a second exclusive lock");
		assert(!holds_shared() && "tree_lock: an exclusive lock under the shared lock");
#endif
		writers.fetch_add(1, std::memory_order_acq_rel);
		m.lock();
		if (writers.fetch_sub(1, std::memory_order_acq_rel) == 1)
			writers.notify_all();
#ifdef DEBUG
		owner.store(std::this_thread::get_id(), std::memory_order_relaxed);
#endif
	}
	bool try_lock() {
		if (!m.try_lock()) return false;
#ifdef DEBUG
		owner.store(std::this_thread::get_id(), std::memory_order_relaxed);
#endif
		return true;
	}
	void unlock() {
#ifdef DEBUG
		owner.store(std::thread::id{}, std::memory_order_relaxed);
#endif
		m.unlock();
	}

	void lock_shared() {
#ifdef DEBUG
		assert(!holds_shared() && "tree_lock: a second shared lock");
		assert(!owns() && "tree_lock: a shared lock under the exclusive lock");
#endif
		// a short spin waits out an insert, a long writer such as a gc sleeps
		for (size_t spin = 0;; ++spin) {
			const size_t w = writers.load(std::memory_order_acquire);
			if (w == 0) break;
			if (spin < short_spin) std::this_thread::yield();
			else writers.wait(w, std::memory_order_acquire);
		}
		m.lock_shared();
#ifdef DEBUG
		held().push_back(this);
#endif
	}
	bool try_lock_shared() {
		if (writers.load(std::memory_order_acquire) != 0) return false;
		if (!m.try_lock_shared()) return false;
#ifdef DEBUG
		held().push_back(this);
#endif
		return true;
	}
	void unlock_shared() {
#ifdef DEBUG
		auto& h = held();
		if (auto it = std::find(h.begin(), h.end(), this); it != h.end())
			h.erase(it);
#endif
		m.unlock_shared();
	}

	size_t waiting_writers() const {
		return writers.load(std::memory_order_acquire);
	}

private:
	static constexpr size_t short_spin = 64;
	std::shared_mutex m;
	std::atomic<size_t> writers{ 0 };
#ifdef DEBUG
	std::atomic<std::thread::id> owner{};
	bool owns() const {
		return owner.load(std::memory_order_relaxed)
			== std::this_thread::get_id();
	}
	static std::vector<const tree_lock*>& held() {
		thread_local std::vector<const tree_lock*> value;
		return value;
	}
	bool holds_shared() const {
		const auto& h = held();
		return std::find(h.begin(), h.end(), this) != h.end();
	}
#endif
};

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__TREE_LOCK_H__
