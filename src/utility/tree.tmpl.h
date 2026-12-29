// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <deque>
#include <mutex>
#include "tree.h"
#include "string_out.h"

namespace idni {

//------------------------------------------------------------------------------

template <typename T>
tref_range<T>::tref_range(tref first_) : first(first_) {}

template <typename T>
tref_range<T>::iterator::iterator(tref node) : current(node) {}

template <typename T>
tref tref_range<T>::iterator::operator*() const {
	return current;
}

template <typename T>
typename tref_range<T>::iterator& tref_range<T>::iterator::operator++() {
	if (current != nullptr) current = bintree<T>::get(current).r;
	return *this;
}

template <typename T>
bool tref_range<T>::iterator::operator!=(const iterator& other) const {
	return current != other.current;
}

template <typename T>
bool tref_range<T>::iterator::operator==(const iterator& other) const {
	return current == other.current;
}

template <typename T>
typename tref_range<T>::iterator tref_range<T>::begin() const {
	return iterator(first);
}

template <typename T>
typename tref_range<T>::iterator tref_range<T>::end() const {
	return iterator(nullptr);
}

template <typename T>
tree_range<T>::tree_range(tref first_) : first(first_) {}

template <typename T>
tree_range<T>::iterator::iterator(tref node) : current(node) {}

template <typename T>
const T& tree_range<T>::iterator::operator*() const {
	return T::get(current);
}

template <typename T>
typename tree_range<T>::iterator& tree_range<T>::iterator::operator++() {
	if (current != nullptr)
		current = T::get(current).r;
	return *this;
}

template <typename T>
bool tree_range<T>::iterator::operator!=(const iterator& other) const {
	return current != other.current;
}

template <typename T>
bool tree_range<T>::iterator::operator==(const iterator& other) const {
	return current == other.current;
}

template <typename T>
typename tree_range<T>::iterator tree_range<T>::begin() const {
	return iterator(first);
}

template <typename T>
typename tree_range<T>::iterator tree_range<T>::end() const {
	return iterator(nullptr);
}

//------------------------------------------------------------------------------

inline const htref& htree::null() {
	static const sp hnull(new htree());
	return hnull;
}
inline tref htree::get() const { return hnd; }
inline bool htree::operator==(const htree& r) const { return hnd == r.hnd; }
inline bool htree::operator< (const htree& r) const { return hnd <  r.hnd; }
//inline htree::~htree() { if (hnd != NULL) M().erase(hnd); }
inline htree::htree(tref h) : hnd(h) { }

//------------------------------------------------------------------------------

template <typename T>
tref bintree<T>::get() const { return reinterpret_cast<tref>(this); }

template <typename T>
std::shared_lock<tree_lock> bintree<T>::read_lock() {
	if (!tree_store_lock) return {};
	return std::shared_lock(mutex());
}

template <typename T>
std::unique_lock<tree_lock> bintree<T>::write_lock() {
	if (!tree_store_lock) return {};
	return std::unique_lock(mutex());
}

// acquire pairs with the release of the last thread in the store
template <typename T>
bintree<T>::use_check::use_check() {
	if (tree_store_lock) return;
	const std::thread::id self = std::this_thread::get_id();
	// only this thread writes its own id, so a nested entry needs no write
	if (user.load(std::memory_order_relaxed) == self) return;
	std::thread::id seen{};
	if (user.compare_exchange_strong(seen, self,
		std::memory_order_acquire, std::memory_order_relaxed))
			mine = true;
	else if (seen != self) tree_store_used_by_two_threads();
}

template <typename T>
bintree<T>::use_check::~use_check() {
	if (mine) user.store(std::thread::id{}, std::memory_order_release);
}

template <typename T>
const htref bintree<T>::geth(tref h) {
	if (h == NULL) return htree::null();
	MC(++geth_calls();)
	auto lock = write_lock();
	use_check in;
	S().rebuild_marked_index();
	auto& m = M();
	auto res = m.find(reinterpret_cast<const bintree*>(h));
	if (res == m.end()) {
		DBG(assert(false && "geth: stale tref not found in M()");)
		return htree::null();
	}
	if (auto sp = res->second.lock()) return sp;
	// an expired handle that gc() did not reset is in handled() already
	if (!res->second.owner_before(htree::wp{})
		&& !htree::wp{}.owner_before(res->second))
			handled().push_back(res->first);
	htref ret(new htree(h));
	res->second = ret;
	return ret;
}

template <typename T>
const bintree<T>& bintree<T>::get(const tref ref) {
	//std::cout<< ref <<"\n";
	DBG(assert(ref != NULL && sizeof(bintree<T>*) == sizeof(tref));)
	return *(bintree<T>*)ref;
}

template <typename T>
const bintree<T>& bintree<T>::get(const htref& h) {
	return get(h->get());
}

template <typename T>
tref bintree<T>::get(const T& v, tref l, tref r) {
	// the hash of bn reads the children, so the check comes first
	use_check in;
	bintree bn(v, l, r);
	// a cached value hash that no longer matches its content poisons the map
	DBG(if constexpr (requires { v.hash; v.hashit(); }) { assert(v.hash == v.hashit()); })
	// Fast path: the node already exists. One thread takes no lock.
	{
		auto lock = read_lock();
		auto& m = M();
		auto it = m.find(bn);
		if (it != m.end()) {
			MC(++get_hits();)
			return reinterpret_cast<tref>(it->first);
		}
	}
	// Slow path: exclusive lock; build the node in the arena and insert it,
	// unless another thread inserted an equal node in between (then the
	// new copy is destroyed and the existing node is returned).
	auto lock = write_lock();
	auto& s = S();
	s.rebuild_marked_index();
	const bintree* p = s.make(bn);
	// destroys the new node unless the index takes it, also when the insert
	// throws (no try/catch: the wasm build has exceptions disabled)
	struct release {
		storage& s;
		const bintree* p;
		~release() { if (p) s.destroy(p); }
	} guard{ s, p };
	auto res = s.insert(p);
	if (res.second) guard.p = nullptr;
	MC(res.second ? ++get_misses() : ++get_hits();)
	return reinterpret_cast<tref>(res.first->first);
}

template <typename T>
tref bintree<T>::replace_value(const T& v) const { return get(v, l, r); }

template <typename T>
void bintree<T>::dump() {
	use_check in;
	std::cout << "-----\n";
	std::cout << "MB:" << M().size() << "\n";
	for (auto& x : M()) {
		std::cout << x.first->str() << " " << x.second.lock() << " "
			<< x.second.use_count() << "\n";
	}
	std::cout << "-----\n";
}

// the lock makes a pause wait for a running gc, and the gc sees it
template <typename T>
bintree<T>::gc_pause::gc_pause() {
	auto lock = read_lock();
	gc_pause_depth.fetch_add(1, std::memory_order_relaxed);
}

inline bool gc_live::contains(tref t) const {
	if (marks) return marks->contains(t);
	return set && set->contains(t);
}

inline gc_live::operator const std::unordered_set<tref>&() const {
	static const std::unordered_set<tref> none;
	if (set) return *set;
	if (!marks) return none;
	if (!copy) copy = std::make_unique<std::unordered_set<tref>>(
		marks->begin(), marks->end());
	return *copy;
}

template <typename T>
void bintree<T>::gc() { collect(nullptr); }

template <typename T>
void bintree<T>::gc(std::unordered_set<tref>& keep) { collect(&keep); }

template <typename T>
bool bintree<T>::gc_if_grown() {
	// the nodes that the last gc of this store kept
	static std::atomic<size_t> live{ 0 };
	if (gc_pause_depth.load() > 0
		|| node_count() <= 2 * live.load() + 4096) return false;
	gc();
	live = node_count();
	return true;
}

template <typename T>
void bintree<T>::collect(std::unordered_set<tref>* keep) {
	// acquire pairs with the release of ~gc_pause
	if (gc_pause_depth.load(std::memory_order_acquire) > 0) return;
	auto lock = write_lock();
	// the callbacks run inside, so a callback that calls get() is nested
	use_check in;
	// a pause opens under the lock, so this check sees every open pause
	if (gc_pause_depth.load(std::memory_order_acquire) > 0) return;
#ifdef __cpp_exceptions
	// a gc skips its work while the memory is too low for the rebuild
	try { S().rebuild_marked_index(); }
	catch (const std::bad_alloc&) { return; }
#endif
	// the size of the last result, to grow the set only a few times
	static size_t last_live = 0;
	gc_live::marks_t marks;
	marks.reserve(last_live);
	// a hand stack, since a deep tree or a long sibling chain overflows
	// the call stack
	trefs todo;
	auto mark = [&marks, &todo](tref root) {
		todo.push_back(root);
		while (!todo.empty()) {
			tref r = todo.back();
			todo.pop_back();
			if (!marks.insert(r).second) continue;
			auto& bn = get(r);
			if (bn.r != NULL) todo.push_back(bn.r);
			if (bn.l != NULL) todo.push_back(bn.l);
		}
	};
	// A live handle makes its node a root. An expired one leaves the list,
	// and its reset frees the control block of the handle.
	auto& m = M();
	auto& hs = handled();
	size_t live_handles = 0;
	for (const bintree* p : hs) {
		auto it = m.find(p);
		if (it == m.end()) continue;
		if (!it->second.expired()) {
			hs[live_handles++] = p;
			mark(p->get());
		} else it->second.reset();
	}
	hs.resize(live_handles);
	if (keep) for (tref t : *keep) mark(t);

	// do not run gc, if no handle expired or empty.
	if (!M().size() || (marks.size() == M().size())) {
		DBG(std::cout << "gc-do nothing:" << marks.size() << "\n";)
		return;
	}

	// Expand: a cache entry whose key is already reachable must keep its
	// value's trefs reachable too, even though they are not children of
	// the key in the tree's own l/r structure. Run to a fixpoint since a
	// newly-marked value tref may itself complete another entry's key
	// (in this cache or another).
	bool grown = true;
	while (grown) {
		grown = false;
		std::unordered_set<tref> to_mark;
		{
			gc_live reachable(marks);
			for (const auto& cb : gc_expand_callbacks)
				cb(reachable, to_mark);
		}
		for (tref t : to_mark)
			if (!marks.contains(t)) mark(t), grown = true;
	}

	// delete non-reachable garbage nodes: unlink each from the index first
	// (its hash and equality read the node), then destroy it and recycle its
	// slot. Reachable nodes are not touched, so their trefs stay valid.
	auto& s = S();
	std::vector<const bintree*> garbage;
	for (const auto& x : *s.index)
		if (!marks.contains(x.first->get())) garbage.push_back(x.first);
		else if (keep) keep->insert(x.first->get());
	s.free_slots.reserve(s.free_slots.size() + garbage.size());
	for (const bintree* p : garbage) {
		s.index->erase(p);
		s.destroy(p);
	}
	last_live = marks.size();

	// call callbacks to rebuild caches
	gc_live kept(marks);
	for (const auto& cb : gc_callbacks) cb(kept);
}

template <typename T>
template <CacheType cache_t>
cache_t& bintree<T>::create_cache() {
	return create_cache<cache_t>({});
}

template <typename T>
template <CacheType cache_t>
cache_t& bintree<T>::create_cache(const cache_t& init) {
	static std::deque<cache_t> caches;
	// Protect both caches and the gc callback lists under the exclusive lock.
	auto lock = write_lock();
	use_check in;
	cache_t& cache = caches.emplace_back(init);

	// Pre-sweep: once this entry's key is fully reachable, its value's
	// trefs must be too - promote them before the sweep runs, since the
	// key -> value link is invisible to ordinary tree-structural marking.
	gc_expand_callbacks.push_back([&cache](const gc_live& reachable,
		std::unordered_set<tref>& to_mark)
	{
		for (auto it = cache.begin(); it != cache.end(); it++) {
			bool key_alive = true;
			for_each_tref_in(it->first, [&](tref t) {
				key_alive = key_alive && reachable.contains(t);
			});
			if (!key_alive) continue;
			for_each_tref_in(it->second, [&](tref t) {
				if (!reachable.contains(t)) to_mark.insert(t);
			});
		}
	});

	// Post-sweep: drop entries referencing a tref that did not survive
	// (dead key, or a value tref belonging to another bintree<T> universe
	// that for_each_tref_in deliberately never introspects, so it can
	// never wrongly veto such an entry - it just isn't checked at all).
	gc_callbacks.push_back([&cache](const gc_live& kept) {
		auto alive = [&kept](const auto& entry) {
			bool ok = true;
			auto check = [&ok, &kept](tref t) {
				ok = ok && kept.contains(t);
			};
			for_each_tref_in(entry.first, check);
			for_each_tref_in(entry.second, check);
			return ok;
		};
		// a copy of the cache costs much, so it runs only when an entry dies
		bool all = true;
		for (auto it = cache.begin(); all && it != cache.end(); it++)
			all = alive(*it);
		if (all) return;
		cache_t new_cache{};
		for (auto it = cache.begin(); it != cache.end(); it++)
			if (alive(*it)) new_cache.emplace(it->first, it->second);
		cache = std::move(new_cache);
	});

	return cache;
}

template <typename T>
bool bintree<T>::operator<(const bintree<T>& o) const {
	if (hash != o.hash) return hash < o.hash;
	if (value != o.value) return value < o.value;
	// Make comparator independent of tref value for fully deterministic ordering
	if (l == o.l) {
		if (r == o.r || o.r == nullptr) return false;
		if (r == nullptr) return true;
		return get(r) < get(o.r);
	} else {
		if (l == nullptr) return true;
		if (o.l == nullptr) return false;
		return get(l) < get(o.l);
	}
}
template <typename T>
bool bintree<T>::operator==(const bintree<T>& o) const {
	return value == o.value && l == o.l && r == o.r;
}

template <typename T>
bintree<T>::bintree(const T& _value, tref _l, tref _r)
	: value(_value), l(_l), r(_r), hash(hashit(_value, _l, _r)) { }

template<typename T>
std::uint64_t bintree<T>::hashit(const T& _value, tref _l, tref _r) const {
	std::uint64_t seed = 0;
	hash_combine(seed, _value,
		_l == nullptr ? 0 : get(_l).hash,
		_r == nullptr ? 0 : get(_r).hash);
	return seed;
}

template <typename T>
std::ostream& bintree<T>::print(std::ostream& o, size_t s) const {
	for (size_t i = 0; i < s; i++)
		o << " " << str() << "\n";
	if (l != NULL) get(l).print(o, s + 1);
	if (r != NULL) get(r).print(o, s + 1);
	return o;
}

template <typename T>
const std::string bintree<T>::str() const {
	std::stringstream ss;
	ss << value << " { " << l << ", " << r << " } <- " << this;
	return ss.str();
}

/*template <typename T>
std::vector<const bintree<T>*> bintree<T>::V;
*/

template <typename T>
bintree<T>::storage::~storage() {
	// destroy the nodes still alive, then release the blocks
	for (const auto& x : *index) x.first->~bintree();
	for (const auto& x : pending) x.first->~bintree();
	std::allocator<bintree> a;
	for (bintree* b : blocks) a.deallocate(b, block_nodes);
}

template <typename T>
const bintree<T>* bintree<T>::storage::make(const bintree& n) {
	bintree* slot;
	if (!free_slots.empty()) {
		// the pop_back() leaves room for the push of destroy()
		slot = free_slots.back();
		free_slots.pop_back();
	} else {
		// room for the push of destroy() that a destructor of the insert calls
		if (free_slots.size() == free_slots.capacity())
			free_slots.reserve(2 * free_slots.size() + 1);
		if (used_in_last == block_nodes) {
			// reserve first, so the push_back below cannot throw and
			// leak the new block
			if (blocks.size() == blocks.capacity())
				blocks.reserve(2 * blocks.size() + 1);
			blocks.push_back(std::allocator<bintree>{}.allocate(block_nodes));
			used_in_last = 0;
		}
		slot = blocks.back() + used_in_last++;
	}
	// returns the slot to the free list when the copy throws (no try/catch:
	// the wasm build has exceptions disabled)
	struct reclaim {
		std::vector<bintree*>& free_slots;
		bintree* slot;
		~reclaim() { if (slot) free_slots.push_back(slot); }
	} guard{ free_slots, slot };
	const bintree* q = ::new (static_cast<void*>(slot)) bintree(n);
	guard.slot = nullptr;
	return q;
}

template <typename T>
void bintree<T>::storage::destroy(const bintree* p) {
	p->~bintree();
	free_slots.push_back(const_cast<bintree*>(p));
}

template <typename T>
std::pair<typename bintree<T>::index_t::iterator, bool>
	bintree<T>::storage::insert(const bintree* p)
{
#ifdef __cpp_exceptions
	try {
		return index->try_emplace(p, htree::wp());
	} catch (const std::bad_alloc&) {
		recover_index(p);
		throw;
	}
#else
	return index->try_emplace(p, htree::wp());
#endif
}

// A growth in place frees the buckets before it allocates the new ones, so a
// failed growth leaves the values with no buckets and p as the last value.
template <typename T>
void bintree<T>::storage::recover_index(const bintree* p) noexcept {
	// a failed add of the value leaves the index valid
	if (index->empty() || index->values().back().first != p) return;
	auto values = std::move(*index).extract();
	values.pop_back();
#ifdef __cpp_exceptions
	try {
#endif
		// the broken map keeps a bucket count, so only a new map rebuilds
		auto rebuilt = std::make_unique<index_t>();
		rebuilt->replace(std::move(values));
		index.swap(rebuilt);
#ifdef __cpp_exceptions
	} catch (...) {
		// the extracted map is empty, so a read finds nothing in it
		pending = std::move(values);
		index_marked = true;
	}
#endif
}

template <typename T>
void bintree<T>::storage::rebuild_marked_index() {
	if (!index_marked) return;
	auto rebuilt = std::make_unique<index_t>();
	rebuilt->replace(std::move(pending));
	index.swap(rebuilt);
	index_marked = false;
}

template <typename T>
typename bintree<T>::storage& bintree<T>::S() {
	static storage s;
	return s;
}

template <typename T>
typename bintree<T>::index_t& bintree<T>::M() { return *S().index; }

template <typename T>
std::vector<const bintree<T>*>& bintree<T>::handled() {
	static std::vector<const bintree*> v;
	return v;
}

template <typename T>
size_t& bintree<T>::get_hits() {
	// a parse reads the counters as deltas of its own thread
	thread_local size_t n = 0;
	return n;
}

template <typename T>
size_t& bintree<T>::get_misses() {
	// a parse reads the counters as deltas of its own thread
	thread_local size_t n = 0;
	return n;
}

template <typename T>
size_t& bintree<T>::geth_calls() {
	// a parse reads the counters as deltas of its own thread
	thread_local size_t n = 0;
	return n;
}

template <typename T>
size_t bintree<T>::node_count() {
	auto lock = read_lock();
	use_check in;
	return S().node_count();
}

template <typename T>
typename bintree<T>::store_counts bintree<T>::store_stats() {
	std::shared_lock lock(mutex());
	use_check in;
	const auto& s = S();
	store_counts c;
	c.entries = s.node_count();
	c.buckets = s.index->bucket_count();
	c.load_factor = s.index->load_factor();
	c.chunks = s.blocks.size();
	c.capacity = s.blocks.size() * storage::block_nodes;
	c.free = s.free_slots.size();
	return c;
}

template <typename T>
void bintree<T>::hash_group_stats(size_t& distinct_hashes,
	size_t& largest_group_size,
	std::array<size_t, 5>& top_group_sizes,
	std::array<size_t, 5>& top_group_triples,
	size_t& distinct_values,
	size_t& distinct_child_pairs,
	size_t& leaf_count,
	size_t& stale_hash_count,
	std::uint64_t& largest_group_hash,
	size_t& largest_group_stale_count)
{
	auto lock = read_lock();
	use_check in;
	auto& m = M();
	std::unordered_map<std::uint64_t, std::vector<const bintree*>> groups;
	for (auto& [node, wp] : m) groups[node->hash].push_back(node);
	distinct_hashes = groups.size();
	std::multimap<size_t, std::uint64_t, std::greater<size_t>> by_size;
	for (auto& [h, nodes] : groups) by_size.emplace(nodes.size(), h);
	largest_group_size = by_size.empty() ? 0 : by_size.begin()->first;
	top_group_sizes.fill(0);
	top_group_triples.fill(0);
	distinct_values = 0;
	distinct_child_pairs = 0;
	leaf_count = 0;
	stale_hash_count = 0;
	largest_group_hash = by_size.empty() ? 0 : by_size.begin()->second;
	largest_group_stale_count = 0;
	for (auto& [node, wp] : m)
		if (node->hashit(node->value, node->l, node->r) != node->hash)
			++stale_hash_count;
	size_t i = 0;
	for (auto it = by_size.begin(); it != by_size.end() && i < 5; ++it, ++i) {
		auto& nodes = groups[it->second];
		top_group_sizes[i] = nodes.size();
		std::set<std::tuple<std::uint64_t, std::uint64_t, std::uint64_t>> triples;
		for (auto* n : nodes) {
			std::uint64_t vh = portable_hash(n->value);
			std::uint64_t lh = n->l == nullptr ? 0 : get(n->l).hash;
			std::uint64_t rh = n->r == nullptr ? 0 : get(n->r).hash;
			triples.emplace(vh, lh, rh);
		}
		top_group_triples[i] = triples.size();
		if (i == 0) {
			// compare real values (operator<), not their hashes,
			// to tell a genuine value collision from children
			// whose stored hashes collide while unequal.
			std::set<T> values;
			std::set<std::pair<tref, tref>> child_pairs;
			for (auto* n : nodes) {
				values.insert(n->value);
				child_pairs.emplace(n->l, n->r);
				if (n->l == nullptr && n->r == nullptr)
					++leaf_count;
				if (n->hashit(n->value, n->l, n->r) != n->hash)
					++largest_group_stale_count;
			}
			distinct_values = values.size();
			distinct_child_pairs = child_pairs.size();
		}
	}
}

//------------------------------------------------------------------------------

template <typename T>
size_t hash_tref<T>::operator()(tref r) const {
	return static_cast<size_t>(bintree<T>::get(r).hash);
}

template<typename T>
size_t hash_lcrs_tref<T>::operator()(tref r) const {
	const lcrs_tree<T>& n = lcrs_tree<T>::get(r);
	std::uint64_t seed = 0;
	const std::uint64_t hash_l = n.l == nullptr
		? 0 : lcrs_tree<T>::get(n.l).hash;
	if constexpr (requires { n.value.hash; })
		hash_combine(seed, n.value.hash, hash_l);
	else    hash_combine(seed, n.value, hash_l);
	return static_cast<size_t>(seed);
}

template <typename T>
size_t hash_htree<T>::operator()(const htree& h) const {
	return hash_tref<T>{}(h.get());
}

template<typename T>
size_t hash_lcrs_htree<T>::operator()(const htree& h) const {
	return hash_lcrs_tref<T>{}(h.get());
}

template <typename T>
bool subtree_equality<T>::operator()(tref a, tref b) const {
	return lcrs_tree<T>::subtree_equals(a, b);
}

template <typename T>
bool subtree_less<T>::operator()(tref a, tref b) const {
	return lcrs_tree<T>::subtree_less(a, b);
}

template <typename T, typename PT>
bool subtree_pair_equal<T, PT>::operator()(const std::pair<tref, PT>& a,
					const std::pair<tref, PT>& b) const
{
	bool r = lcrs_tree<T>::subtree_equals(a.first, b.first);
	if constexpr (std::is_same_v<PT, tref>)
		r = r && lcrs_tree<T>::subtree_equals(a.second, b.second);
	else r = r && a.second == b.second;
	return r;
}

template <typename T, typename PT>
size_t subtree_pair_hash<T, PT>::operator()(const std::pair<tref, PT>& p) const
{
	std::uint64_t seed = 0;
	if constexpr (std::is_same_v<PT, tref>)
		hash_combine(seed, hash_lcrs_tref<T>{}(p.first),
					hash_lcrs_tref<T>{}(p.second));
	else hash_combine(seed, hash_lcrs_tref<T>{}(p.first), p.second);
	return static_cast<size_t>(seed);
}

template <typename T, typename PT>
bool subtree_pair_less<T, PT>::operator()(const std::pair<tref, PT>& a,
					const std::pair<tref, PT>& b) const
{
	if (lcrs_tree<T>::subtree_less(a.first, b.first)) return true;
	if (!lcrs_tree<T>::subtree_equals(a.first, b.first)) return false;
	// a.first and b.first are equal here
	if constexpr (std::is_same_v<PT, tref>)
		return lcrs_tree<T>::subtree_less(a.second, b.second);
	else return a.second < b.second;
}

template<typename node>
bool subtree_bool_bool_tuple_equality<node>::operator()(
	const std::tuple<tref, bool, bool>& a,
	const std::tuple<tref, bool, bool>& b) const {
	return lcrs_tree<node>::subtree_equals(std::get<0>(a), std::get<0>(b))
		&& std::get<1>(a) == std::get<1>(b)
			&& std::get<2>(a) == std::get<2>(b);
}

template<typename node>
bool subtree_bool_bool_tuple_less<node>::operator()(
	const std::tuple<tref, bool, bool>& a,
	const std::tuple<tref, bool, bool>& b) const
{
	if (lcrs_tree<node>::subtree_less(std::get<0>(a), std::get<0>(b)))
		return true;
	if (lcrs_tree<node>::subtree_less(std::get<0>(b), std::get<0>(a)))
		return false;
	if (std::get<1>(a) < std::get<1>(b)) return true;
	if (std::get<1>(b) < std::get<1>(a)) return false;
	return std::get<2>(a) < std::get<2>(b);
}

template<typename node>
bool subtree_vec_contains(const trefs& vec, tref val) {
	using tree = lcrs_tree<node>;
	return std::find_if(vec.begin(), vec.end(), [&val](tref v) {
		return tree::get(v) == tree::get(val);
	}) != vec.end();
}

// The less comparator is independent of tref addresses
// enabling deterministic orderings
template <typename T>
bool lcrs_tree<T>::operator<(const lcrs_tree<T>& o) const {
	if (this->value != o.value) return this->value < o.value;
	// This check ensures that we do not traverse equal trees
	if (this->l == o.l || o.l == nullptr) return false;
	if (this->l == nullptr) return true;
	return bintree<T>::get(this->l) < bintree<T>::get(o.l);
}

template <typename T>
bool lcrs_tree<T>::operator==(const lcrs_tree<T>& o) const {
	return this->value == o.value && this->l == o.l;
}

template <typename T>
bool lcrs_tree<T>::subtree_equals(tref a, tref b) {
	if (a == b) return true;
	if (a == nullptr || b == nullptr) return false;
	return lcrs_tree<T>::get(a) == lcrs_tree<T>::get(b);
}

template <typename T>
bool lcrs_tree<T>::subtree_less(tref a, tref b) {
	if (a == b) return false;
	if (a == nullptr) return true;
	if (b == nullptr) return false;
	return lcrs_tree<T>::get(a) < lcrs_tree<T>::get(b);
}

template <typename T>
bool lcrs_tree<T>::contains_subtree(const trefs& nodes, tref search) {
	for (const tref& n : nodes) if (subtree_equals(n, search)) return true;
	return false;
}

//------------------------------------------------------------------------------
// handles

template <typename T>
tref lcrs_tree<T>::get() const { return reinterpret_cast<tref>(this); }

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::get(const htref& h) {
	return (const lcrs_tree<T>&) bintree<T>::get(h);
}

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::get(tref ref) {
	DBG(assert(ref != nullptr);)
	return (const lcrs_tree<T>&) bintree<T>::get(ref);
}

template <typename T>
const htref lcrs_tree<T>::geth(tref h) { return bintree<T>::geth(h); }

//------------------------------------------------------------------------------
// creation with tref childs

template <typename T>
tref lcrs_tree<T>::get_raw(const T& v, const tref* ch, size_t len, tref r) {
	// Children arrive as separate subtrees; the sibling chain linking them
	// is what gets interned. A tail of the list that is already chained as
	// needed is taken as it stands, since interning is canonical and
	// building it again yields the same nodes.
	size_t i = len;
	tref pr = nullptr;
	if (len > 0 && get(ch[len - 1]).r == nullptr) {
		pr = ch[--i];
		while (i > 0 && get(ch[i - 1]).r == pr) pr = ch[--i];
	}
	while (i > 0) --i,
		pr = bintree<T>::get(get(ch[i]).value, get(ch[i]).l, pr);
	return bintree<T>::get(v, pr, r);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, const tref* ch, size_t len, tref r) {
	// Snapshot hook under shared lock; call it after releasing the lock
	// to avoid holding hook_mutex() while bintree::get() acquires mutex().
	hook_function h;
	{
		auto lock = hook_read_lock();
		typename bintree<T>::use_check in;
		if (!use_hooks || !hook) return get_raw(v, ch, len, r);
		h = hook;
	}
	return h(v, ch, len, r);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, const trefs& ch, tref r) {
	return get(v, ch.data(), ch.size(), r);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, const std::initializer_list<tref>& ch,
	tref r)
{
	return get(v, std::data(ch), ch.size(), r);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v) {
	return get(v, (const tref*) nullptr, 0, nullptr);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, tref child) {
	return get(v, &child, 1);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, tref ch1, tref ch2) {
	return get(v, { ch1, ch2 });
}

template <typename T>
tref lcrs_tree<T>::get(tref n, tref r) {
	if (get(n).r == r) return n;
	return bintree<T>::get(get(n).value, get(n).l, r);
}

//------------------------------------------------------------------------------
// creation with node childs

template <typename T>
tref lcrs_tree<T>::get(const T& v, const T* ch, size_t len, tref r) {
	// because of possible hook, this has to go through get with trefs
	trefs nch;
	for (size_t i = 0; i < len; ++i) nch.push_back(get(ch[i]));
	return get(v, std::data(nch), len, r);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, const std::vector<T>& children, tref r) {
	return get(v, children.data(), children.size(), r);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, const std::initializer_list<T>& ch, tref r) {
	return get(v, std::data(ch), ch.size(), r);
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, const T& child) {
	return get(v, get(child));
}

template <typename T>
tref lcrs_tree<T>::get(const T& v, const T& ch1, const T& ch2) {
	return get(v, { ch1, ch2 });
}

template<typename T>
tref lcrs_tree<T>::add_sibling(tref n, tref s, int_t pos) {
	const lcrs_tree<T>& t = get(n);
	if (pos < 0) {
		// Add sibling at back
		if (t.r == nullptr) {
			// node has no sibling
			return bintree<T>::get(t.value, t.l, s);
		} else {
			tref ns = add_sibling(t.r, s, -1);
			return bintree<T>::get(t.value, t.l, ns);
		}
	} else {
		if (pos == 0) {
			// Add sibling now
			if (t.r != nullptr) {
				tref ns = bintree<T>::get(get(s).value, get(s).l, t.r);
				return bintree<T>::get(t.value, t.l, ns);
			}
			else return bintree<T>::get(t.value, t.l, s);
		} else {
			if (t.r != nullptr) {
				// Move to next sibling
				tref ns = add_sibling(t.r, s, pos - 1);
				return bintree<T>::get(t.value, t.l, ns);
			} else {
				// Reached end of siblings before specified pos
				return bintree<T>::get(t.value, t.l, s);
			}
		}
	}
}

template<typename T>
tref lcrs_tree<T>::add_child(tref n, tref c, int_t pos) {
	const lcrs_tree<T>& t = get(n);
	if (t.l == nullptr)
		return bintree<T>::get(t.value, c, t.r);
	tref nc = add_sibling(t.l, c, pos);
	return bintree<T>::get(t.value, nc, t.r);
}

template<typename T>
tref lcrs_tree<T>::remove_sibling(tref n, int_t pos) {
	const lcrs_tree<T>& t = get(n);
	if (pos < 0) {
		// Remove current node
		if (t.r == nullptr) {
			return nullptr;
		} else {
			tref ns = remove_sibling(t.r, -1);
			return bintree<T>::get(t.value, t.l, ns);
		}
	} else {
		if (pos == 0) {
			// Remove current node
			if (t.r != nullptr) {
				return bintree<T>::get(get(t.r).value, get(t.r).l, get(t.r).r);
			}
			else return nullptr;
		} else {
			if (t.r != nullptr) {
				// Move to next sibling
				tref ns = remove_sibling(t.r, pos - 1);
				return bintree<T>::get(t.value, t.l, ns);
			} else {
				// No sibling to move to
				return n;
			}
		}
	}
}

template<typename T>
tref lcrs_tree<T>::remove_child(tref n, int_t pos) {
	const lcrs_tree<T>& t = get(n);
	// If no child is present
	if (t.l == nullptr) return n;
	tref nc = remove_sibling(t.l, pos);
	return bintree<T>::get(t.value, nc, t.r);
}

template <typename T>
tref lcrs_tree<T>::trim_right_sibling(tref n) {
	const lcrs_tree<T>& t = get(n);
	// A node with no right sibling is already its own trimmed form, and
	// interning would only find it again under the intern map's lock.
	if (t.r == nullptr) return n;
	return bintree<T>::get(t.value, t.l, nullptr);
}

template <typename T>
bool lcrs_tree<T>::has_right_sibling() const { return this->r != nullptr; }

template <typename T>
bool lcrs_tree<T>::has_child() const { return this->l != nullptr; }

template <typename T>
tref lcrs_tree<T>::right_sibling() const { return this->r; }

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::right_sibling_tree() const {
	return get(this->r);
}

template <typename T>
tref lcrs_tree<T>::left_child() const { return this->l; }

template <typename T>
size_t lcrs_tree<T>::children_size() const {
	size_t len = 0;
	get_kary_children(nullptr, len);
	return len;
}

//fills caller allocated child array upto len size
//with child ids. If child is nullptr, then just
//calculates number of children in len.
//caller's responsibility to free allocated memory
template <typename T>
bool lcrs_tree<T>::get_kary_children(tref* child, size_t& len) const {
	/*
	htref curp = htree::get(this->l);
	// having a vector here misses the whole point. got to be
	// something like get_next_child, or, get_nchilds and then
	// the user provides an array (ptr alloced with alloca()) to
	// fill all childs.
	// that's problem #1. problem #2 is that we shouldn't return
	// handles, only ids. we definitely dont want to create handles
	// for all trees in the system.
	std::vector<htref> childs;
	while (curp != htree::null())
		childs.push_back(curp), curp = htree::get(get(curp).r);
	return childs;

	//resp: now no vector, and only ids returned in user defined array
	*/
	// DBG(std::cout<<"\n----");
	if (len > 0 && child == nullptr) return len = 0, false;
	len = 0;
	tref cur = this->l;
	while (cur != NULL) {
		//DBG(std::cout<<"\n"<<bintree<T>::get(cur).str()<<"\n");
		if (child != nullptr) child[len] = cur;
		++len, cur = bintree<T>::get(cur).r;
	}
	// DBG(std::cout<<"\n----");
	return true;
}

template <typename T>
bool lcrs_tree<T>::get_children(tref* ch, size_t& len) const {
	return get_kary_children(ch, len);
}

template <typename T>
trefs lcrs_tree<T>::get_children() const {
	trefs ch;
	for (tref c : children()) ch.push_back(c);
	return ch;
}

template <typename T>
tref lcrs_tree<T>::child(size_t n) const {
	size_t i = 0;
	for (tref c : children()) {
		if (i > n) break;
		if (i == n) return c;
		++i;
	}
	return nullptr;
}

template <typename T>
tref_range<T> lcrs_tree<T>::children() const { return tref_range<T>(this->l); }

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::operator[](size_t n) const {
	return child_tree(n);
}

template <typename T>
tref lcrs_tree<T>::first() const { return this->l; }

template <typename T>
tref lcrs_tree<T>::second() const { return child(1); }

template <typename T>
tref lcrs_tree<T>::third() const { return child(2); }

template <typename T>
tref lcrs_tree<T>::only_child() const {
	tref r = nullptr;
	for (tref c : children())
		if (c == nullptr || r != nullptr) return nullptr;
		else r = c;
	return r;
}

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::child_tree(size_t n) const {
	return lcrs_tree<T>::get(child(n));
}

template <typename T>
tree_range<lcrs_tree<T>> lcrs_tree<T>::children_trees() const {
	return tree_range<lcrs_tree<T>>(this->l);
}

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::first_tree() const {
	return lcrs_tree<T>::get(first());
}

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::second_tree() const {
	return lcrs_tree<T>::get(second());
}

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::third_tree() const {
	return lcrs_tree<T>::get(third());
}

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::only_child_tree() const {
	return lcrs_tree<T>::get(only_child());
}

template <typename T>
std::ostream& lcrs_tree<T>::print(std::ostream& os, size_t s) const {
	size_t level = s;
	auto on_enter = [&os, &level](tref n) {
		for (size_t i = 0; i < level; i++) os << "\t";
		os << get(n).value;
		// DBG(os << " *" << n;)
		os << "\n";
		++level;
	};
	auto on_leave = [&level](tref) { --level; };
	pre_order<T>(get()).visit(on_enter, all, on_leave);
	return os;
}

template <typename T>
std::string lcrs_tree<T>::print_to_str(size_t s) const {
	// a stringstream keeps a failed allocation as badbit and cuts the text
	string_out ss;
	return print(ss, s), ss.str();
}

template <typename T>
std::ostream& lcrs_tree<T>::print_in_line(std::ostream& os,
	std::string open, std::string close, std::string sep) const
{

// #define DEBUG_PRINT_IN_LINE

	auto on_enter = [&os, open](tref n, [[maybe_unused]] tref parent) {
#ifdef DEBUG_PRINT_IN_LINE
		auto nt = lcrs_tree<T>::get(n).value;
		auto pnt = parent ? lcrs_tree<T>::get(parent).value : T{};
		std::cerr << "[" << nt << " " << pnt << "]";
		os << "<" << get(n).value << ">";
#else // DEBUG_PRINT_IN_LINE

		os << get(n).value;
		if (bool print_lcrs_pointers = false;
			print_lcrs_pointers)
		{
			const auto& t = lcrs_tree<T>::get(n);
			os << " [" << n ;
			if (t.has_child())         os << " __ " << t.left_child();
			if (t.has_right_sibling()) os << " >> " << t.right_sibling() << "] ";
			os << "] ";
		}

#endif // DEBUG_PRINT_IN_LINE

		if (get(n).has_child()) os << open;
	};
	auto on_leave = [&os, close](tref n, [[maybe_unused]] tref parent) {
#ifdef DEBUG_PRINT_IN_LINE
		auto nt = lcrs_tree<T>::get(n).value;
		auto pnt = parent ? lcrs_tree<T>::get(parent).value : T{};
		std::cerr << "\n\t[/" << nt << " " << pnt << "/]";
#endif // DEBUG_PRINT_IN_LINE

		if (get(n).has_child()) os << close;
	};
	auto on_between = [&os, sep](
		[[maybe_unused]] tref n, [[maybe_unused]] tref parent) {
#ifdef DEBUG_PRINT_IN_LINE
		auto nt = lcrs_tree<T>::get(n).value;
		auto pnt = parent ? lcrs_tree<T>::get(parent).value : T{};
		std::cerr << " [|" << nt << " " << pnt << "|]";
		os << "<" << sep << ">";
#else // DEBUG_PRINT_IN_LINE

		os << sep;

#endif // DEBUG_PRINT_IN_LINE
	};
	pre_order<T>(get()).visit(on_enter, all, on_leave, on_between);
	return os;
}

template <typename T>
std::string lcrs_tree<T>::print_in_line_to_str(
	std::string open, std::string close, std::string sep) const
{
	std::stringstream ss;
	return print_in_line(ss, open, close, sep), ss.str();
}

template <typename T>
std::ostream& lcrs_tree<T>::dump(std::ostream& os, tref n, bool subtree) {
	const auto& t = get(n);
	os << t.value;
	if (bool print_pointers = false; print_pointers) {
		os << " [" << n ;
		if (t.has_child())         os << " __ " << t.left_child();
		if (t.has_right_sibling()) os << " >> " << t.right_sibling();
		os << "]";
	}
	if (subtree) t.print_in_line(os << " ");
	return os;
}

template <typename T>
std::string lcrs_tree<T>::dump_to_str(tref n, bool subtree) {
	std::stringstream ss;
	return dump(ss, n, subtree), ss.str();
}

template <typename T>
std::ostream& lcrs_tree<T>::dump(std::ostream& os, bool subtree) const {
	return dump(os, get(), subtree);
}

template <typename T>
std::string lcrs_tree<T>::dump_to_str(bool subtree) const {
	return dump_to_str(get(), subtree);
}

template <typename T>
const lcrs_tree<T>& lcrs_tree<T>::dump(bool subtree) const {
	return dump(std::cout, subtree), *this;
}

template <typename node>
std::ostream& dump(std::ostream& os, const std::map<tref, tref>& m,
	bool subtree)
{
	using tree = lcrs_tree<node>;
	os << "tref_map: " << m.size() << "\n";
	for (const auto& [k, v] : m) {
		os << "\t";
		tree::dump(os, k, subtree);
		os << " -> ";
		tree::dump(os, v, subtree);
		os << "\n";
	}
	return os << "----------------------------------\n";
}

template <typename node>
std::string dump_to_str(const std::map<tref, tref>& m, bool subtree) {
	std::stringstream ss;
	return dump<node>(ss, m, subtree), ss.str();
}

template <typename node>
std::ostream& dump(std::ostream& os, const subtree_map<node, tref>& m,
	bool subtree)
{
	using tree = lcrs_tree<node>;
	os << "subtree_map: " << m.size() << "\n";
	for (const auto& [k, v] : m) {
		os << "\t";
		tree::dump(os, k, subtree);
		os << " -> ";
		tree::dump(os, v, subtree);
		os << "\n";
	}
	return os << "----------------------------------\n";
}

template <typename node>
std::string dump_to_str(const subtree_map<node, tref>& m, bool subtree) {
	std::stringstream ss;
	return dump<node>(ss, m, subtree), ss.str();
}

//------------------------------------------------------------------------------
// hooks

template <typename node>
std::shared_lock<std::shared_mutex> lcrs_tree<node>::hook_read_lock() {
	if (!tree_store_lock) return {};
	return std::shared_lock(hook_mutex());
}

template <typename node>
std::unique_lock<std::shared_mutex> lcrs_tree<node>::hook_write_lock() {
	if (!tree_store_lock) return {};
	return std::unique_lock(hook_mutex());
}

template <typename node>
void lcrs_tree<node>::set_hook(hook_function h) {
	auto lock = hook_write_lock();
	typename bintree<node>::use_check in;
	hook = h;
}

template <typename node>
void lcrs_tree<node>::reset_hook() {
	auto lock = hook_write_lock();
	typename bintree<node>::use_check in;
	hook = nullptr;
}

template <typename node>
bool lcrs_tree<node>::is_hooked() {
	auto lock = hook_read_lock();
	typename bintree<node>::use_check in;
	return hook != nullptr;
}

//------------------------------------------------------------------------------

// helper to get value from a cache
template <typename node>
tref get_cached(tref n, const std::map<tref, tref>& cache) {
	if (auto it = cache.find(n); it != cache.end())
		return it->second;
	return n;
}

// helper to get value from a subtree cached map (using subtree_equality)
template <typename node>
tref get_cached(tref n, const subtree_map<node, tref>& cache) {
	if (auto it = cache.find(n); it != cache.end())
		return it->second;
	return n;
}

// helper to get a value from a cache using subtree_equality
template <typename node>
tref get_cached_subtree(tref n, const std::map<tref, tref>& cache) {
	using tree = lcrs_tree<node>;
	const auto& t = tree::get(n);
	for (auto it = cache.begin(); it != cache.end(); ++it) {
		if (tree::get(it->first) == t) {
			n = it->second;
			break;
		}
	}
	return n;
}

template <typename node>
bool is_cached_subtree(tref n, const std::unordered_set<tref>& cache) {
	using tree = lcrs_tree<node>;
	const auto& t = tree::get(n);
	for (auto it = cache.begin(); it != cache.end(); ++it)
		if (tree::get(*it) == t) return true;
	return false;
}


//------------------------------------------------------------------------------
// merge_trees implementation

template <typename T, typename JoinFn, typename MismatchFn>
tref merge_trees(tref a, tref b, JoinFn&& join_fn, MismatchFn&& mismatch_fn) {
	// local cache keyed by (a, b) pointer pair
	struct PairHash {
		size_t operator()(const std::pair<tref, tref>& p) const noexcept {
			std::hash<tref> h;
			size_t seed = h(p.first) ^ (h(p.second) * 2654435761u);
			return seed;
		}
	};
	std::unordered_map<std::pair<tref,tref>, tref, PairHash> cache;

	// recursive lambda with memoization
	auto impl = [&](auto& self, tref x, tref y) -> tref {
		if (x == y) return x;
		if (x == nullptr) return mismatch_fn(y, nullptr);
		if (y == nullptr) return mismatch_fn(x, nullptr);

		auto key = std::make_pair(x, y);
		auto it = cache.find(key);
		if (it != cache.end()) return it->second;

		const auto& nx = bintree<T>::get(x);
		const auto& ny = bintree<T>::get(y);

		T joined = join_fn(nx.value, ny.value);
		tref merged_l = self(self, nx.l, ny.l);
		tref merged_r = self(self, nx.r, ny.r);

		tref result = bintree<T>::get(joined, merged_l, merged_r);
		cache.emplace(key, result);
		return result;
	};

	return impl(impl, a, b);
}

//------------------------------------------------------------------------------

} // idni namespace
