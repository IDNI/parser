// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__UTILITY__TREE_H__
#define __IDNI__UTILITY__TREE_H__

#include <array>
#include <vector>
#include <initializer_list>
#include <utility>
#include <tuple>
#include <functional>
#include <type_traits>
#include <set>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <iostream>
#include <sstream>
#include <cassert>
#include <iterator>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <shared_mutex>
#include <atomic>
#include <thread>
#include "ankerl/unordered_dense.h"
#include "../defs.h"
#include "tree_lock.h"
#include "tree_types.h"

namespace idni {

//------------------------------------------------------------------------------

// @brief range of tree node reference handles usable in range-based for loops
template <typename T>
struct tref_range {
	tref first;
	tref_range(tref first);
	struct iterator {
		using iterator_category = std::forward_iterator_tag;
		using value_type = tref;
		using difference_type = std::ptrdiff_t;
		using pointer = tref*;
		using reference = tref&;

		tref current;
		iterator(tref id);
		tref operator*() const;
		iterator& operator++();
		bool operator!=(const iterator& other) const;
		bool operator==(const iterator& other) const;
	};
	iterator begin() const;
	iterator end() const;
};

// @brief range of tree nodes usable in range-based for loops returning tree nodes
template <typename T>
struct tree_range {
	tref first;
	tree_range(tref first);
	struct iterator {
		using iterator_category = std::forward_iterator_tag;
		using value_type = const T&;
		using difference_type = std::ptrdiff_t;
		using pointer = const T*;
		using reference = const T&;

		tref current;
		iterator(tref id);
		const T& operator*() const;
		iterator& operator++();
		bool operator!=(const iterator& other) const;
		bool operator==(const iterator& other) const;
	};
	iterator begin() const;
	iterator end() const;
};

//------------------------------------------------------------------------------

// common predicates / callbacks
inline static const auto all = [](const auto&) static { return true; };
inline static const auto none = [](const auto&) static { return false; };
inline static const auto identity = [](const auto& n) static { return n; };
inline static const auto do_nothing = [](const auto&) static {};

//------------------------------------------------------------------------------
// rewriter types

namespace rewriter {

rules merge(const rules& rs1, const rules& rs2);

}

//------------------------------------------------------------------------------

// Concept satisfied by a type that explicitly enumerates the trefs it holds,
// via `void for_each_tref(f) const` calling `f(tref)` for each one. This is
// how a key/value type opts in to being walked by `for_each_tref_in()` below;
// see that function for why opting in (rather than reflecting blindly) is
// required.
template <typename V>
concept HasForEachTref = requires(const V& v) {
	{ v.for_each_tref([](tref) {}) };
};

/**
 * @brief Invoke `f(t)` for every `tref` reachable from `v`, for the shapes a
 * gc cache is allowed to introspect: `v` itself if `V` is `tref`, each
 * element if `V` is a fixed-arity tuple/pair (recursively), or whatever `v`
 * yields if `V` satisfies `HasForEachTref`.
 *
 * Deliberately NOT walked: containers like `std::vector<tref>`/`trefs`. A
 * `tref` is an untyped pointer with no record of which `bintree<T>` it
 * belongs to, and some caches legitimately store trefs from a *different*
 * `bintree<T>` than the one the cache is registered under in a container
 * (e.g. `bdd_fv_cache_t` in `tau_bdd.h`, keyed by a BDD-tree tref but valued
 * with a `trefs` of outer formula-tree trefs) - blindly walking such a
 * container here would check/mark those trefs against the wrong tree's
 * `M()`. Fixed-arity tuple/pair shapes and `HasForEachTref` opt-ins are safe
 * because whoever wrote that key/value type already committed to a single,
 * specific `bintree<T>` universe for those fields.
 */
template <typename V, typename F>
void for_each_tref_in(const V& v, F&& f) {
	using D = std::decay_t<V>;
	if constexpr (std::is_same_v<D, tref>) {
		f(v);
	} else if constexpr (HasForEachTref<D>) {
		v.for_each_tref(f);
	} else if constexpr (requires { std::tuple_size<D>::value; }) {
		std::apply([&](const auto&... elems) {
			(for_each_tref_in(elems, f), ...);
		}, v);
	}
	// else: nothing to collect (e.g. a plain size_t/int_t/htref field).
}

// Concept for caches holding bintree nodes
template <typename cache_t>
concept CacheType = requires {
	typename cache_t;
	typename cache_t::const_iterator;
	typename cache_t::key_type;
	typename cache_t::mapped_type;
	typename cache_t::size_type;
} &&
requires(cache_t& cache, const typename cache_t::key_type& key,
		const typename cache_t::mapped_type& value) {
	{ cache.emplace(key, value) } -> std::convertible_to<std::pair<typename cache_t::const_iterator, bool>>;
	{ cache.begin() } -> std::convertible_to<typename cache_t::const_iterator>;
	{ cache.end() } -> std::convertible_to<typename cache_t::const_iterator>;
	{ cache.size() } -> std::convertible_to<typename cache_t::size_type>;
	{ cache.contains(key) } -> std::convertible_to<bool>;
};

/// The nodes that a garbage collection keeps, as a gc callback sees them.
/// A callback that takes a `std::unordered_set<tref>` still works: the
/// conversion makes one copy of the set for each collection.
class gc_live {
public:
	using marks_t = ankerl::unordered_dense::set<tref>;
	// keeps no node
	gc_live() = default;
	gc_live(const std::unordered_set<tref>& s) : set(&s) {}
	explicit gc_live(const marks_t& m) : marks(&m) {}
	gc_live(const gc_live&) = delete;
	gc_live& operator=(const gc_live&) = delete;
	bool contains(tref t) const;
	size_t count(tref t) const { return contains(t) ? 1 : 0; }
	operator const std::unordered_set<tref>&() const;
private:
	const marks_t* marks = nullptr;
	const std::unordered_set<tref>* set = nullptr;
	mutable std::unique_ptr<std::unordered_set<tref>> copy;
};

/// Switch of the lock of the tree store of every node type, off by default.
/// A program turns it on at its start, before a second thread.
inline bool tree_store_lock = false;

// The library raises no exception, and the second thread must not change
// the store, so the process stops.
[[noreturn]] inline void tree_store_used_by_two_threads() {
	std::fputs("tree store: two threads at the same time with "
		"tree_store_lock off\n", stderr);
	std::abort();
}

template <typename C, typename T> struct pnode_type;
template <typename NodeT> struct forest;
template <typename T> struct lcrs_tree;
template <typename C, typename T> class parser;

/**
 * @brief Binary tree (each node has left and right child)
 * @tparam T The type of the tree node stored as a value
 */
template <typename T>
struct bintree {
	/**
	 * @brief Value of a node of node type T
	 */
	const T value;
	/**
	 * @brief Left child of the binary tree node
	 */
	const tref l;

	/**
	 * @brief Right child of the binary tree node
	 */
	const tref r;

	/**
	 * @brief Hash of binary tree node
	 */
	const std::uint64_t hash;

	/**
	 * @brief Get nodes's tref id
	 * @return The tree node's tref
	 */
	tref get() const;

	/**
	 * @brief Get the tree node from its tref id
	 * @param id The tree node
	 * @return The tree node's id
	 */
	static const bintree& get(const tref id);

	/**
	 * @brief Get the tree node from handle
	 * @param h The tree node handle
	 * @return The tree node
	 */
	static const bintree& get(const htref& h);

	/**
	 * @brief Get the tree node shared handle preventing it from gc
	 * @param id The tree node's ref
	 * @return The tree node's shared handle (preventing from gc)
	 */
	static const htref geth(tref id);

	/**
	 * @brief Create a new tree node from value and left and right children
	 * @param v The value
	 * @param l The left child
	 * @param r The right child
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, tref l, tref r);

	/**
	 * @brief Create a new tree node from a new value while keeping the left and right children
	 * @param v The new value
	 * @return The new tree node's tref id
	 */
	tref replace_value(const T& v) const;

	/**
	 * @brief Dump the tree (including all its nodes) to stdout
	 */
	static void dump();

	/**
	 * @brief Nesting depth of gc_pause scopes; gc() is a no-op while > 0
	 */
	inline static std::atomic<int> gc_pause_depth{0};

	/**
	 * @brief RAII scope disabling gc for its lifetime; nests safely, unlike
	 * a raw flag a nested traversal would clear on the way out.
	 */
	struct gc_pause {
		gc_pause();
		// release: the paused reads happen before the erase of the next gc
		~gc_pause() { gc_pause_depth.fetch_sub(1, std::memory_order_release); }
		gc_pause(const gc_pause&) = delete;
		gc_pause& operator=(const gc_pause&) = delete;
	};

	// Protects M() and gc_callbacks; shared for reads, exclusive for writes/gc.
	static tree_lock& mutex() {
		static tree_lock value;
		return value;
	}
	// A lock of mutex() that holds nothing while tree_store_lock is off.
	static std::shared_lock<tree_lock> read_lock();
	static std::unique_lock<tree_lock> write_lock();

	/**
	 * @brief Garbage collect tree nodes
	 */
	static void gc();

	/**
	 * @brief Garbage collect tree nodes
	 * @param keep The set of nodes to exclude from being gc-ed. After gc, it contains all existing nodes.
	 */
	static void gc(std::unordered_set<tref>& keep);

	/// gc() when the store holds more than twice the nodes that its last such
	/// gc kept, plus 4096. True when it ran, false in a pause of any thread.
	static bool gc_if_grown();

	using gc_callback = std::function<void(const gc_live& kept)>;
	/**
	 * @brief Vector of functions to be used during a call to garbage
	 * collection in order to clean created caches from invalid references
	 */
	inline static std::vector<gc_callback> gc_callbacks{};

	using gc_expand_callback = std::function<void(
		const gc_live& reachable, std::unordered_set<tref>& to_mark)>;
	/**
	 * @brief Vector of functions consulted, to a fixpoint, BEFORE the sweep
	 * phase of gc. Each is given the currently-reachable set and may add
	 * further trefs to `to_mark` (e.g. "this cache's key is reachable, so
	 * its value's trefs must be preserved too") - such trefs get marked
	 * reachable and are not swept. Needed because a cache's key -> value
	 * association is not part of the tree's own l/r structure, so nothing
	 * else would keep those value trefs alive across a sweep.
	 */
	inline static std::vector<gc_expand_callback> gc_expand_callbacks{};

	/**
	 * @brief Create a cache of type cache_t that is garbage collected
	 * @tparam cache_t The type of the cache
	 * @return A reference to the created cache
	 */
	template <CacheType cache_t>
	static cache_t& create_cache();

	/**
	 * @brief Create a cache of type cache_t that is garbage collected
	 * @tparam cache_t The type of the cache
	 * @param init The initial cache content
	 * @return A reference to the created cache
	 */
	 template <CacheType cache_t>
	 static cache_t& create_cache(const cache_t& init);

	/**
	 * @brief Print the tree to an ostream.
	 * @param os The ostream to print to.
	 * @param l The indentation level.
	 * @return The ostream.
	 */
	std::ostream& print(std::ostream& os, size_t l = 0) const;

	bool operator<(const bintree& o) const;
	bool operator==(const bintree& o) const;

	// Public so parser code can snapshot/read these around a parse; counted
	// in get() beside M(), guarded by MC() so they cost nothing when off.
	// Never reset, so they also serve as the totals of the calling thread.
	static size_t& get_hits();
	static size_t& get_misses();
	static size_t& geth_calls();
	static size_t node_count();

	/// The size of the node store, for diagnosing lookup and memory cost.
	struct store_counts {
		size_t entries = 0;      ///< the nodes in the store
		size_t buckets = 0;      ///< the buckets of the index
		double load_factor = 0.0;
		size_t chunks = 0;       ///< the chunks of the arena
		size_t capacity = 0;     ///< the node slots in all chunks
		size_t free = 0;         ///< the slots on the free list
	};
	/// The counts of the store: the intern index and the node arena.
	static store_counts store_stats();

	/// Groups M() by stored hash, to tell real collisions from a missing
	/// hash input. The stale counts compare node.hash with a new hashit().
	static void hash_group_stats(size_t& distinct_hashes,
		size_t& largest_group_size,
		std::array<size_t, 5>& top_group_sizes,
		std::array<size_t, 5>& top_group_triples,
		size_t& distinct_values,
		size_t& distinct_child_pairs,
		size_t& leaf_count,
		size_t& stale_hash_count,
		std::uint64_t& largest_group_hash,
		size_t& largest_group_stale_count);
protected:
	/**
	 * @brief Constructor for a new tree node from value and left and right children
	 * @param _value The value
	 * @param _l The left child
	 * @param _r The right child
	 */
	explicit bintree(const T& _value, tref _l = nullptr, tref _r = nullptr);

	/**
	 * Use to produce hash for bintree node
	 */
	std::uint64_t hashit (const T& _value, tref _l, tref _r) const;

	/**
	 * @brief Get the string representation of the node (for debugging)
	 * @return The string representation of the node.
	 */
	const std::string str() const;

	/**
	 * @brief Hash of an interned node read through its pointer. It also
	 * hashes a node value, so the index can be searched with a temporary.
	 */
	struct node_ptr_hash {
		using is_transparent = void;
		std::uint64_t operator()(const bintree* p) const { return p->hash; }
		std::uint64_t operator()(const bintree& b) const { return b.hash; }
	};

	/**
	 * @brief Equality of interned nodes by content (value and children),
	 * read through their pointers, with mixed forms for searching.
	 */
	struct node_ptr_eq {
		using is_transparent = void;
		bool operator()(const bintree* a, const bintree* b) const {
			return a == b || *a == *b;
		}
		bool operator()(const bintree& a, const bintree* b) const {
			return a == *b;
		}
		bool operator()(const bintree* a, const bintree& b) const {
			return *a == b;
		}
	};

	/**
	 * @brief Intern index: an open-addressing map from each live node to
	 * its weak handle. Its keys point into the node arena (see storage), so
	 * the map may move its entries while every node, and every tref, stays.
	 */
	using index_t = ankerl::unordered_dense::map<const bintree*,
		htree::wp, node_ptr_hash, node_ptr_eq>;

	/**
	 * @brief Node storage: the intern index and an arena of fixed-size
	 * blocks. A node is constructed in place and never moves, so a tref (its
	 * address) stays valid across inserts AND erases of other nodes. gc()
	 * destroys a swept node and puts its slot on a free list for reuse.
	 */
	struct storage {
		static constexpr size_t block_nodes = 4096;
		// a pointer, because the move of the index allocates in noexcept
		std::unique_ptr<index_t> index = std::make_unique<index_t>();
		// the nodes of a marked index, which holds no value until its rebuild
		typename index_t::value_container_type pending;
		bool index_marked = false;
		std::vector<bintree*> blocks;
		std::vector<bintree*> free_slots;
		size_t used_in_last = block_nodes;
		storage() = default;
		storage(const storage&) = delete;
		storage& operator=(const storage&) = delete;
		~storage();
		// constructs a copy of n in a free slot and returns its address
		const bintree* make(const bintree& n);
		// destroys the node at p and recycles its slot
		void destroy(const bintree* p);
		// inserts p into the index, and keeps the index valid when this throws
		std::pair<typename index_t::iterator, bool> insert(const bintree* p);
		// rebuilds the buckets after a failed growth of the index for p
		void recover_index(const bintree* p) noexcept;
		// a write calls it under the write lock before it uses the index
		void rebuild_marked_index();
		// the node count, also while the index is marked
		size_t node_count() const { return index->size() + pending.size(); }
	};
	static storage& S();

	/**
	 * @brief The intern index of all live nodes and their handles
	 */
	static index_t& M();

	// The nodes that geth() gave a handle, once each. gc() reads its roots
	// here, so it does not walk the whole M(). The list keeps nodes, not
	// entries, because the index moves its entries on an erase.
	static std::vector<const bintree*>& handled();

	static void collect(std::unordered_set<tref>* keep);
private:
	template <typename C, typename U> friend struct pnode_type;
	template <typename N> friend struct forest;
	friend struct lcrs_tree<T>;
	template <typename C, typename U> friend class parser;
	// The thread inside the store while tree_store_lock is off.
	inline static std::atomic<std::thread::id> user{};
	// Each entry into the store while tree_store_lock is off holds one. A
	// second thread stops the process. A nested entry of one thread passes.
	class use_check {
	public:
		use_check();
		~use_check();
		use_check(const use_check&) = delete;
		use_check& operator=(const use_check&) = delete;
	private:
		bool mine = false;
	};
};

template <typename T> struct pre_order;
template <typename T> struct post_order;

template <typename T>
struct hash_tref {
	size_t operator()(tref r) const;
};

// Hash ignores right child, since it is sibling
template <typename T>
struct hash_lcrs_tref {
	size_t operator()(tref r) const;
};

template <typename T>
struct hash_htree {
	size_t operator()(const htree& h) const;
};

// Hash ignores right child, since it is sibling
template <typename T>
struct hash_lcrs_htree {
	size_t operator()(const htree& h) const;
};

template <typename T>
struct subtree_equality {
	bool operator()(tref a, tref b) const;
};

template <typename T>
struct subtree_less {
	bool operator()(tref a, tref b) const;
};

template <typename T, typename PT>
struct subtree_pair_equal {
	bool operator()(const std::pair<tref, PT>& a,
			const std::pair<tref, PT>& b) const;
};

// Hashes a pair by subtree identity, ignoring the right sibling, to match how
// subtree_pair_equal compares one. An unordered container requires that equal
// keys hash alike, and the same subtree in another position is a different
// pointer with the same identity.
template <typename T, typename PT>
struct subtree_pair_hash {
	size_t operator()(const std::pair<tref, PT>& p) const;
};

template <typename T, typename PT>
struct subtree_pair_less {
	bool operator()(const std::pair<tref, PT>& a,
			const std::pair<tref, PT>& b) const;
};

template <typename node>
struct subtree_bool_bool_tuple_equality {
	bool operator()(const std::tuple<tref, bool, bool>& a,
			const std::tuple<tref, bool, bool>& b) const;
};

template <typename node>
struct subtree_bool_bool_tuple_less {
	bool operator()(const std::tuple<tref, bool, bool>& a,
			const std::tuple<tref, bool, bool>& b) const;
};

template <typename node>
using subtree_set = std::set<tref, subtree_less<node>>;

template <typename node, typename PT>
using subtree_map = std::map<tref, PT, subtree_less<node>>;

template <typename node>
using subtree_unordered_set = std::unordered_set<tref,
				hash_lcrs_tref<node>, subtree_equality<node>>;

template <typename node, typename PT>
using subtree_unordered_map = std::unordered_map<tref, PT,
				hash_lcrs_tref<node>, subtree_equality<node>>;

template <typename node>
bool subtree_vec_contains(const trefs& vec, tref val);

// Structural constraint for a matcher usable with the forwarding methods
// below (match/search/search_all/replace/...). utility/ must not depend
// on format/treemr/, so this names the shape a matcher needs - `match`
// and `search` each taking a `tref` and returning something bool-like -
// rather than naming treemr::matcher<NodeT> itself.
template <typename M>
concept tree_matcher = requires(M& m, tref n) {
	{ m.match(n) } -> std::convertible_to<bool>;
	{ m.search(n) } -> std::convertible_to<bool>;
};

/**
 * @brief Left child right sibling tree
 * @tparam T The type of the tree node value
 */
template <typename T>
struct lcrs_tree : public bintree<T> {
	friend post_order<T>;
	friend pre_order<T>;

	bool operator==(const lcrs_tree<T>& other) const;
	bool operator<(const lcrs_tree<T>& other) const;
	static bool subtree_equals(tref a, tref b);
	static bool subtree_less(tref a, tref b);

	/**
	 * @brief Check if vector of trefs `nodes` contain a subtree `search` using `subtree_equals()`
	 * @param nodes The nodes to check
	 * @param search The subtree to search for
	 * @return True if the `nodes` contains the `search` node, false otherwise
	 */
	 static bool contains_subtree(const trefs& nodes, tref search);

	/**
	 * @brief Get node's tref
	 * @return The tree node reference
	 */
	tref get() const;

	/**
	 * @brief Get the tree node from its tref id
	 * @param id The tree node's tref id
	 * @return The tree node's id
	 */
	static const lcrs_tree<T>& get(tref id);

	/**
	 * @brief Get the tree node from its handle
	 * @param h The tree node handle
	 * @return The tree node
	 */
	static const lcrs_tree<T>& get(const htref& h);

	/**
	 * @brief Get the tree node shared handle
	 * @param id The tree node's tref id
	 * @return The tree node shared handle
	 */
	static const htref geth(tref id);

	// creation with tref childs

	/**
	 * @brief Creates new tree node from value and children and right sibling without triggering hooks
	 * @param v The value
	 * @param ch The children pointer / array
	 * @param len The number of children
	 * @param r The right sibling
	 * @return The new tree node's tref id
	 */
	static tref get_raw(const T& v, const tref* ch = nullptr,
					size_t len = 0, tref r = nullptr);

	/**
	 * @brief Creates new tree node from value and children and right sibling
	 * @param v The value
	 * @param ch The children pointer / array
	 * @param len The number of children
	 * @param r The right sibling
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, const tref* ch, size_t len,
		tref r = nullptr);

	/**
	 * @brief Creates new tree node from value and children and right sibling
	 * @param v The value
	 * @param ch The children vector
	 * @param r The right sibling
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, const trefs& ch, tref r = nullptr);

	/**
	 * @brief Creates new tree node from value and children
	 * @param v The value
	 * @param ch The children trefs in an initializer list
	 * @param r The right sibling
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, const std::initializer_list<tref>& ch,
		tref r = nullptr);

	/**
	 * @brief Creates new tree leaf node from value
	 * @param v The value
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v);

	/**
	 * @brief Creates new tree node from value and tref of a child
	 * @param v The node
	 * @param ch The child's tref
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, tref ch);

	/**
	 * @brief Creates new tree node from value and two children trefs
	 * @param v The node
	 * @param ch1 The first child
	 * @param ch2 The second child
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, tref ch1, tref ch2);

	/**
	 * @brief Creates a new tree node from node n and sets right sibling
	 * @param n The node we want to copy and set right sibling for
	 * @param r The right sibling
	 * @return The new tree node's tref id
	 */
	static tref get(tref n, tref r);

	// creation with node childs

	/**
	 * @brief Creates new tree node from value and childdren array / pointer
	 * @param v The node
	 * @param ch Children pointer / array
	 * @param len The number of children
	 * @param r The right sibling
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, const T* ch, size_t len, tref r = nullptr);

	/**
	 * @brief Creates new tree node from value and children vector of nodes
	 * @param v The node
	 * @param children Children nodes vector
	 * @param r The right sibling
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, const std::vector<T>& children,
		tref r = nullptr);

	/**
	 * @brief Creates new tree node from value and children tref initializer list
	 * @param v The node
	 * @param children Children nodes initializer list
	 * @param r The right sibling
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, const std::initializer_list<T>& children,
		tref r = nullptr);

	/**
	 * @brief Creates new tree node from value and child node
	 * @param v The node
	 * @param ch The child node
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, const T& ch);

	/**
	 * @brief Creates new tree node from value and two child nodes
	 * @param v The node
	 * @param ch1 The first child node
	 * @param ch2 The second child node
	 * @return The new tree node's tref id
	 */
	static tref get(const T& v, const T& ch1, const T& ch2);

	/**
	 * @brief Adds a sibling to nodes siblings at position pos by default at
	 * back
	 * @param n Current tree node
	 * @param s Sibling to add
	 * @param pos Position at which to add the sibling
	 * @return Resulting tree node with added sibling
	 */
	static tref add_sibling(tref n, tref s, int_t pos = -1);

	/**
	 * @brief Adds a child to a tree node by default at back
	 * @param n Current tree node
	 * @param c Child to add
	 * @param pos Position in children of n for c
	 * @return Resulting tree node having c as pos-th child
	 */
	static tref add_child(tref n, tref c, int_t pos = -1);

	/**
	 * @brief Removes a sibling from a tree node by default at back
	 * @param n Current tree node
	 * @param pos Position at which to remove the sibling
	 * @return Resulting tree node with removed sibling
	 */
	static tref remove_sibling(tref n, int_t pos = -1);

	/**
	 * @brief Removes a child from a tree node by default at back
	 * @param n Current tree node
	 * @param pos Position of child to remove
	 * @return Resulting tree node with child removed
	 */
	static tref remove_child(tref n, int_t pos = -1);

	/**
	 * @brief Trim the right sibling of the node
	 * @param n The node to trim
	 * @return The node without its right sibling, which is @p n itself
	 * when it has none
	 */
	static tref trim_right_sibling(tref n);

	/**
	 * @brief Check if the node has a right sibling
	 * @return True if the node has a right sibling, false otherwise
	 */
	bool has_right_sibling() const;

	/**
	 * @brief Check if the node has a child
	 * @return True if the node has a child, false otherwise
	 */
	bool has_child() const;

	/**
	 * @brief Get the left sibling of the node
	 * @return The left sibling of the node
	 */
	tref right_sibling() const;

	/**
	 * @brief Get the right sibling tree of the node without safety checks!
	 * @return The right sibling tree of the node
	 */
	const lcrs_tree<T>& right_sibling_tree() const;

	/**
	 * @brief Get the child of the node
	 * @return The child of the node
	 */
	tref left_child() const;

	/**
	 * @brief Get the number of children
	 * @return The number of children
	 */
	size_t children_size() const;

	/**
	 * @brief Return children trefs or calculate size
	 * @param ch Data pointer to fill with children trefs or nullptr to get size
	 * @param len Reference to the number of children to populate or to be populated with size
	 * @return The new tree node's tref id
	 * Fills caller allocated child array upto len size with child ids.
	 * If child is nullptr, then just calculates number of children in len.
	 * Caller's responsibility to free allocated memory.
	 */
	bool get_kary_children(tref* ch, size_t& len) const;
	bool get_children(tref* ch, size_t& len) const;

	/**
	 * @brief Get the children trefs
	 * @return The children trefs
	 */
	trefs get_children() const;

	/**
	 * @brief Get the children tref range usable in range-based for loops
	 * @return tref_range with iterator
	 */
	tref_range<T> children() const;

	/**
	 * @brief Get the children tree nodes range usable in range-based for loops
	 * @return tree_range with iterator
	 */
	tree_range<lcrs_tree<T>> children_trees() const;

	/**
	 * @brief Get the child node's tref id
	 * @param n The index of the child
	 * @return The child node's tref id
	 */
	tref child(size_t n) const;

	/**
	 * @brief Get the first child node's tref id
	 * @return The first child node's tref id
	 */
	tref first()  const;

	/**
	 * @brief Get the second child node's tref id
	 * @return The second child node's tref id
	 */
	tref second() const;

	/**
	 * @brief Get the third child node's tref id
	 * @return The third child node's tref id
	 */
	tref third()  const;

	/**
	 * @brief Get the only child's tref id. Return nullptr if not only
	 * @return The only child node's tref id or nullptr
	 */
	tref only_child() const;

	/**
	 * @brief Get the child tree node from its index without checks for safety!
	 * @param n The index of the child
	 * @return The child tree node
	 */
	const lcrs_tree<T>& child_tree(size_t n) const;

	/**
	 * @brief Get the child tree node from its index without checks for safety! (alias for child_tree(n))
	 * @param n The index of the child
	 * @return The child tree node
	 */
	const lcrs_tree<T>& operator[](size_t n) const;

	/**
	 * @brief Get the first child tree node without checks for safety!
	 * @return The child tree node
	 */
	const lcrs_tree<T>& first_tree() const;

	/**
	 * @brief Get the second child tree node without checks for safety!
	 * @return The child tree node
	 */
	const lcrs_tree<T>& second_tree() const;

	/**
	 * @brief Get the third child tree node without checks for safety!
	 * @return The child tree node
	 */
	const lcrs_tree<T>& third_tree()  const;

	/**
	 * @brief Get the only child's tree node without checks for safety!
	 * @return The only child tree node
	 */
	const lcrs_tree<T>& only_child_tree() const;

	/**
	 * @brief Print the tree to an ostream
	 * @param os The ostream to print to
	 * @param l The indentation level
	 * @return The ostream
	 */
	std::ostream& print(std::ostream& os, size_t l = 0) const;

	/**
	 * @brief Print the tree to a string
	 * @param l The indentation level
	 * @return The string
	 */
	std::string print_to_str(size_t l = 0) const;

	/**
	 * @brief Print the tree to an ostream in line
	 * @param os The ostream to print to
	 * @param open The opening string
	 * @param close The closing string
	 * @param sep The separator string
	 * @return The ostream
	 */
	std::ostream& print_in_line(std::ostream& os,
		std::string open = " { ", std::string close = " }",
		std::string sep = ", ") const;

	/**
	 * @brief Print the tree to a string in line
	 * @param open The opening string
	 * @param close The closing string
	 * @param sep The separator string
	 * @return The string
	 */
	std::string print_in_line_to_str(
		std::string open = " { ", std::string close = " }",
		std::string sep = ", ") const;

	/**
	 * @brief Dump the node to an ostream
	 * @param os The ostream to print to
	 * @param n The tree node to dump
	 * @param subtree with node's subtree
	 * @return The ostream
	 */
	static std::ostream& dump(std::ostream& os, tref n, bool subtree = true);

	/**
	 * @brief Dump the node to a string
	 * @param n The tree node to dump
	 * @param subtree with node's subtree
	 * @return The string
	 */
	static std::string dump_to_str(tref n, bool subtree = true);

	/**
	 * @brief Dump the node to an ostream
	 * @param os The ostream to print to
	 * @param subtree with node's subtree
	 * @return The ostream
	 */
	std::ostream& dump(std::ostream& os, bool subtree = true) const;

	/**
	 * @brief Dump the node to astring
	 * @param subtree with node's subtree
	 * @return The string
	 */
	std::string dump_to_str(bool subtree = true) const;

	/**
	 * @brief Dump the node to std::cout
	 * @param subtree with node's subtree
	 * @return The node itself
	 * This method can be used to simply add ".dump()" anywhere
	 * to lcrs_tree<T> instance for simple debugging.
	 * Example:
	 *         auto t = lcrs_tree<int>::get(0);
	 *         if (t.value == 1) ...
	 * Dumping the node:
	 *         if (t.dump().value == 1) ...
	 */
	const lcrs_tree<T>& dump(bool subtree = true) const;

	// hooks

	inline static bool use_hooks = true;
	using hook_function
		= std::function<tref(const T&, const tref*, size_t, tref)>;
	inline static hook_function hook = nullptr;
	// Protects hook and use_hooks (shared for reads, exclusive for set/reset).
	static std::shared_mutex& hook_mutex() {
		static std::shared_mutex value;
		return value;
	}
	// A lock of hook_mutex() that holds nothing while tree_store_lock is off.
	static std::shared_lock<std::shared_mutex> hook_read_lock();
	static std::unique_lock<std::shared_mutex> hook_write_lock();
	inline static void set_hook(hook_function h);
	inline static void reset_hook();
	inline static bool is_hooked();

	// rewriter API available directly on the tree

	// delete all top nodes that satisfy a predicate.
	tref trim_top(const auto& query) const;

	// select all top nodes that satisfy a predicate and return them.
	trefs select_top(const auto& query) const;

	// select all subnodes that satisfy a predicate according to the extractor and return them.
	trefs select_subnodes(const auto& query, const auto& extractor) const;

	// select all nodes that satisfy a predicate and return them.
	trefs select_all(const auto& query) const;

	// Select all nodes in input that satisfy query ignoring subtrees under a node satisfying until
	trefs select_all_until(const auto& query, const auto& until) const;

	// Select top nodes in input that satisfy query ignoring subtrees under a node satisfying until
	trefs select_top_until(const auto& query, const auto& until) const;

	// find the first node that satisfy a predicate and return it.
	tref find_top(const auto& query) const;

	// Select single top node in input that satisfy query ignoring subtrees under a node satisfying until
	tref find_top_until(const auto& query, const auto& until) const;

	// find the first node that satisfy a predicate and return it.
	tref find_bottom(const auto& query) const;

	tref replace(const std::map<tref, tref>& changes) const;
	tref replace(const subtree_map<T, tref>& changes) const;
	tref replace(tref what, tref with) const;

	// Replace nodes in n according to changes while skipping subtrees that don't satisfy query
	tref replace_if(const subtree_map<T, tref>& changes, const auto& query) const;

	// Replace nodes in n according to changes while skipping subtrees that satisfy query
	tref replace_until(const subtree_map<T, tref>& changes, const auto& query) const;

	// TODO (LOW) consider adding a similar function for replace_node...

	// apply a rule to a tree using the predicate to pattern_matcher.
	tref apply_rule(const rewriter::rule& r, const auto& is_capture) const;

	// apply a rule to a tree using the predicate to pattern_matcher and skipping
	// unnecessary subtrees
	tref apply_if(const rewriter::rule& r, const auto& is_capture,
						const auto& predicate) const;

	// apply a substitution to a rule according to a given matcher, this method is
	// use internaly by apply and apply with skip.
	tref apply(tref s, const auto& matcher) const;

	// treemr matcher API available directly on the tree. `matcher` is
	// anything shaped like treemr::matcher<T> (see tree_matcher above);
	// trailing args forward as-is, so this header never names treemr's
	// ambig_mode. `trim_top` also exists above, unconstrained: this
	// overload wins for a `matcher` argument by constrained partial
	// ordering, verified with a real call in the treemr test suite.

	template <tree_matcher M, typename... Args>
	auto match(M& matcher, Args&&... args) const {
		return matcher.match(get(), std::forward<Args>(args)...);
	}

	template <tree_matcher M, typename... Args>
	auto search(M& matcher, Args&&... args) const {
		return matcher.search(get(), std::forward<Args>(args)...);
	}

	template <tree_matcher M, typename... Args>
	auto search_all(M& matcher, Args&&... args) const {
		return matcher.search_all(get(), std::forward<Args>(args)...);
	}

	template <tree_matcher M, typename... Args>
	auto replace(M& matcher, Args&&... args) const {
		return matcher.replace(get(), std::forward<Args>(args)...);
	}

	template <tree_matcher M, typename... Args>
	auto replace_if(M& matcher, Args&&... args) const {
		return matcher.replace_if(get(), std::forward<Args>(args)...);
	}

	template <tree_matcher M, typename... Args>
	auto replace_until(M& matcher, Args&&... args) const {
		return matcher.replace_until(get(), std::forward<Args>(args)...);
	}

	template <tree_matcher M, typename... Args>
	auto trim(M& matcher, Args&&... args) const {
		return matcher.trim(get(), std::forward<Args>(args)...);
	}

	template <tree_matcher M, typename... Args>
	auto trim_top(M& matcher, Args&&... args) const {
		return matcher.trim_top(get(), std::forward<Args>(args)...);
	}
};

// The builder wraps node values, not nonterminal ids, so each tree type keeps
// its own node factory: a parser tree takes pnode values with their literal
// and span.
template <typename Tree>
struct tree_builder {
	using value_type = std::remove_cvref_t<
		decltype(std::declval<const Tree&>().value)>;

	trefs children;

	tree_builder() = default;
	tree_builder(tref t) : children{ t } {}
	tree_builder(trefs ch) : children(std::move(ch)) {}

	tree_builder operator|(const value_type& v) const {
		return tree_builder(Tree::get(v, children));
	}

	tree_builder operator,(const tree_builder& other) const {
		trefs combined = children;
		combined.insert(combined.end(),
			other.children.begin(), other.children.end());
		return tree_builder(std::move(combined));
	}

	size_t size() const { return children.size(); }
	bool empty() const { return children.empty(); }

	operator tref() const {
		assert(children.size() == 1);
		return children.size() == 1 ? children.front() : nullptr;
	}
};

template <typename node>
std::ostream& dump(std::ostream& os, const std::map<tref, tref>& m,
	bool subtree = true);

template <typename node>
std::ostream& dump(std::ostream& os, const subtree_map<node, tref>& m,
	bool subtree = true);

template <typename node>
std::string dump_to_str(const std::map<tref, tref>& m, bool subtree = true);


template <typename node>
std::string dump_to_str(const subtree_map<node, tref>& m,
	bool subtree = true);

// helper to get value from a cache
template <typename node>
tref get_cached(tref n, const std::map<tref, tref>& cache);

// helper to get value from a subtree cached map (using subtree_equality)
template <typename node>
tref get_cached(tref n, const subtree_map<node, tref>& cache);

// helper to get a value from a cache using subtree_equality
template <typename node>
tref get_cached_subtree(tref n, const std::map<tref, tref>& cache);

template <typename node>
bool is_cached_subtree(tref n, const std::unordered_set<tref>& cache);

//------------------------------------------------------------------------------
// post_order and pre_order traversals
// - can be used with lcrs_tree, tree and their descendants
// - does not work with bintree

/**
 * @brief Struct for tree traversals in post order
 *
 * A callback taking two arguments -- f or visit_subtree -- is given the node
 * and the node whose child list the traversal is walking, null at the root.
 * One taking a single argument is given the node alone.
 *
 * @tparam node Tree node type
 *
 * A callback takes `(tref)` or `(tref, tref parent)`. The parent is the
 * original node, before the traversal rebuilds it. The root gets `nullptr`.
 */
template <typename node>
struct post_order {
	using tree = lcrs_tree<node>;

	explicit post_order(tref n);
	explicit post_order(const htref& h);

	/**
	 * @brief Apply f in post order to root according to visit_subtree.
	 * If f is applied to a node, its children are already transformed by f.
	 * f and visit_subtree cannot share information: a subtree the memo already holds is not entered again and f is not called on it, while visit_subtree is called at every occurrence
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @return The tree obtained after applying f to root
	 */
	template <size_t slot = 0>
	tref apply_unique(auto& f, auto& visit_subtree);

	/**
	 * @brief Apply f in post order to root.
	 * If f is applied to a node, its children are already transformed by f
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @return The tree obtained after applying f to root
	 */
	template <size_t slot = 0>
	tref apply_unique(auto& f);

	/**
	 * @brief Call visit in post order on the nodes of root according to visit_subtree.
	 * If visit returns false on a node, the traversal is terminated
	 * @param visit Function to call on each node
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 */
	void search(auto& visit, auto& visit_subtree);

	/**
	 * @brief Call visit in post order on the nodes of root.
	 * If visit returns false on a node, the traversal is terminated
	 * @param visit Function to call on each node
	 */
	void search(auto& visit);

	/**
	 * @brief Call visit in post order on each node of root according to visit_subtree.
	 * Equal nodes are not visited twice.
	 * If visit returns false on a node, the traversal is terminated
	 * @param visit Function to call on each node
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 */
	void search_unique(auto& visit, auto& visit_subtree);

	/**
	 * @brief Call visit in post order on each node of root.
	 * Equal nodes are not visited twice.
	 * If visit returns false on a node, the traversal is terminated
	 * @param visit Function to call on each node
	 */
	void search_unique(auto& visit);

private:
	tref root;
	using cache_t = std::unordered_map<std::pair<tref, size_t>, tref,
		subtree_pair_hash<node, size_t>, subtree_pair_equal<node,
			size_t>>;
	inline static cache_t& m = bintree<node>::template create_cache<cache_t>();

	template <size_t slot>
	tref traverse(tref n, auto& f, auto& visit_subtree);

	template<bool unique>
	void const_traverse(tref n, auto& visit, auto& visit_subtree);
};

// Post order walk in constant space, done by temporarily rewriting the right
// pointers of the tree it walks. That is unsafe here: nodes are interned, so
// the rewrite is seen by every holder of the same subtree, and it invalidates
// the hash each node is stored under. Use post_order, which walks iteratively
// in space proportional to depth.
template <typename node>
struct morris_post_order
{
	morris_post_order(tref root);
	void search(auto &visit);
private:
	tref root;
	void traverse(tref &n, auto &f);
	void traverse_right_list(tref from, auto &f);
};



/**
 * @brief Struct for tree traversals in pre order
 *
 * A callback taking two arguments -- f, up or visit_subtree -- is given the
 * node and the node whose child list the traversal is walking, null at the
 * root. One taking a single argument is given the node alone.
 *
 * @tparam node Tree node type
 */
template<typename node>
struct pre_order {
	using tree = lcrs_tree<node>;

	explicit pre_order(tref n);
	explicit pre_order(const htref& h);

	/**
	 * @brief Apply f in pre order to root according to visit_subtree.
	 * If f is applied to a node, the traversal will continue with the children of the transformed node
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. The function can have side effects
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function to apply to processed node in post order
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply(auto& f, auto& visit_subtree, auto& up);

	/**
	 * @brief Apply f in pre order to root.
	 * If f is applied to a node, the traversal will continue with the children of the transformed node
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. The function can have side effects
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply(auto& f);

	/**
	 * @brief Apply f in pre order to root according to visit_subtree.
	 * If f is applied to a node resulting in a change, its children are not traversed
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. The function can have side effects
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function to apply to processed node in post order
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_until_change(auto& f, auto& visit_subtree, auto& up);

	/**
	 * @brief Apply f in pre order to root while revisiting already visited nodes.
	 * If f is applied to a node resulting in a change, its children are not traversed
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. The function can have side effects
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_until_change(auto& f);

	/**
	 * @brief Apply f in pre order to root according to visit_subtree.
	 * If f is applied to a node, the traversal will continue with the children of the transformed node.
	 * up is called on every node f was applied to, also on a node whose subtree the memo already holds and is not entered again
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Its result must depend on the node alone, due to memorization
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function to apply to processed node in post order. Its result must depend on the node alone, due to memorization
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique(auto& f, auto& visit_subtree, auto& up);

	/**
	 * @brief Apply f in pre order to root according to visit_subtree.
	 * If f is applied to a node, the traversal will continue with the children of the transformed node
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function to apply to processed node in post order
	 * @param cache_ok Decides whether a node's transformed result may enter the cache
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique(auto& f, auto& visit_subtree, auto& up, auto& cache_ok);

	/**
	 * @brief Apply f in pre order to root according to visit_subtree.
	 * If f is applied to a node, the traversal will continue with the children of the transformed node
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique(auto& f, auto& visit_subtree);

	/**
	 * @brief Apply f in pre order to root while caching only results cache_ok accepts.
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @param cache_ok Decides whether a node's transformed result may enter the cache
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique_if(auto& f, auto& cache_ok);

	/**
	 * @brief Apply f in pre order to root.
	 * If f is applied to a node, the traversal will continue with the children of the transformed node
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique(auto& f);

	/**
	 * @brief Like apply_unique, for an f and an up that cannot share information.
	 * A subtree the memo already holds is not entered again and up is not called on it: the memo stores the result of up
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function to apply to processed node in post order. Must not have side effects due to memorization
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique_pure(auto& f, auto& visit_subtree, auto& up);

	/**
	 * @brief Apply f in pre order to root according to visit_subtree.
	 * If f is applied to a node resulting in a change, its children are not traversed
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function to apply to processed node in post order
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique_until_change(auto& f, auto& visit_subtree, auto& up);

	/**
	 * @brief Apply f in pre order to root according to visit_subtree.
	 * If f is applied to a node resulting in a change, its children are not traversed
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique_until_change(auto& f, auto& visit_subtree);

	/**
	 * @brief Apply f in pre order to root.
	 * If f is applied to a node resulting in a change, its children are not traversed
	 * @tparam slot Memory slot to use for memorization, disabled by default
	 * @param f Function to apply on each node. Must not have side effects due to memorization
	 * @return The tree obtained after applying f to root
	 */
	template<size_t slot = 0>
	tref apply_unique_until_change(auto& f);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * If visit returns false on a node, the traversal terminates
	 * @param visit The function called on nodes
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function called on visited nodes in post order
	 * @param between Function called between children of a node
	 */
	void search(auto& visit, auto& visit_subtree, auto& up, auto& between);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * If visit returns false on a node, the traversal terminates
	 * @param visit The function called on nodes
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function called on visited nodes in post order
	 */
	void search(auto& visit, auto& visit_subtree, auto& up);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * If visit returns false on a node, the traversal terminates
	 * @param visit The function called on nodes
	 */
	void search(auto& visit);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * Equal nodes are not visited twice.
	 * If visit returns false on a node, the traversal terminates
	 * @param visit The function called on nodes
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function called on visited nodes in post order
	 */
	void search_unique(auto& visit, auto& visit_subtree, auto& up);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * Equal nodes are not visited twice.
	 * If visit returns false on a node, the traversal terminates
	 * @param visit The function called on nodes
	 */
	void search_unique(auto& visit);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * If visit returns false on a node, its children are not visited
	 * @param visit The function called on nodes
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function called on visited nodes in post order
	 * @param between Function called between children of a node
	 */
	void visit(auto& visit, auto& visit_subtree, auto& up, auto& between);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * If visit returns false on a node, its children are not visited
	 * @param visit The function called on nodes
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function called on visited nodes in post order
	 */
	void visit(auto& visit, auto& visit_subtree, auto& up);

	/**
	 * @brief Call visit in pre order on the nodes of root.
	 * If visit returns false on a node, its children are not visited
	 * @param visit The function called on nodes
	 */
	void visit(auto& visit);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * Equal nodes are not visited twice.
	 * If visit returns false on a node, its children are not visited
	 * @param visit The function called on nodes
	 * @param visit_subtree If a node does not satisfy visit_subtree, children are not visited. Taking two arguments, it is called with the node and its parent, null at the root
	 * @param up Function called on visited nodes in post order
	 */
	void visit_unique(auto& visit, auto& visit_subtree, auto& up);

	/**
	 * @brief Call visit in pre order on the nodes of root according to visit_subtree.
	 * Equal nodes are not visited twice.
	 * If visit returns false on a node, its children are not visited
	 * @param visit The function called on nodes
	 */
	void visit_unique(auto& visit);

#ifdef MEASURE_TRAVERSER_DEPTH
	std::pair<size_t, size_t> get_tree_depth_and_size();
#endif //MEASURE_TRAVERSER_DEPTH

private:
	tref root;
	using cache_t = std::unordered_map<std::pair<tref, size_t>, tref,
		subtree_pair_hash<node, size_t>, subtree_pair_equal<node,
			size_t>>;
	inline static cache_t& m = bintree<node>::template create_cache<cache_t>();

	// Accepts every result; the traversals that cache unconditionally pass
	// it as their cache_ok.
	static bool cache_all(tref, tref) { return true; }

	// `pure` says what a unique traversal's memo stores: the result of
	// `up`, so that a memo hit skips `up`, or the node `up` was given, so
	// that `up` runs on every hit
	template<bool break_on_change, size_t slot, bool unique, bool pure>
	tref traverse(tref n, auto& f, auto& visit_subtree, auto& up,
						[[maybe_unused]] auto& cache_ok);

	template<bool search, bool unique>
	void const_traverse(tref n, auto& visit, auto& visit_subtree,
						auto& up, auto& between);
};

namespace rewriter {

// a environment is a map from captures to tree nodes, it is used
// to keep track of the captures that have been unified and their
// corresponding tree nodes.
template <typename node>
using environment = subtree_map<node, tref>;

} // rewriter namespace

//------------------------------------------------------------------------------
// Union-Find over interned tree nodes (tref). Uses path-halving and union by rank.
// Two trefs comparing equal under subtree_equality are already same-class.
template <typename node>
struct tref_union_find {
	tref find(tref x);           // path-halving find
	tref unite(tref x, tref y);  // merge, return representative
	bool same(tref x, tref y) { return find(x) == find(y); }
	void each_class(auto&& cb) const;  // cb(representative, vector<tref>)
private:
	subtree_unordered_map<node, tref>    parent;
	subtree_unordered_map<node, size_t> rank;
	tref root_of(tref x);
};

template <typename node>
tref tref_union_find<node>::root_of(tref x) {
	// path-halving: make every other node on the path point to its grandparent
	while (true) {
		auto it = parent.find(x);
		if (it == parent.end() || it->second == x) return x;
		tref p = it->second;
		auto gp_it = parent.find(p);
		if (gp_it != parent.end() && gp_it->second != p)
			it->second = gp_it->second; // point to grandparent
		x = it->second;
	}
}

template <typename node>
tref tref_union_find<node>::find(tref x) {
	auto it = parent.find(x);
	if (it == parent.end()) {
		parent.emplace(x, x);
		rank.emplace(x, 0u);
		return x;
	}
	return root_of(x);
}

template <typename node>
tref tref_union_find<node>::unite(tref x, tref y) {
	x = find(x);
	y = find(y);
	if (x == y) return x;
	size_t rx = rank.count(x) ? rank[x] : 0u;
	size_t ry = rank.count(y) ? rank[y] : 0u;
	if (rx < ry) std::swap(x, y);
	parent[y] = x;
	if (rx == ry) rank[x]++;
	return x;
}

template <typename node>
void tref_union_find<node>::each_class(auto&& cb) const {
	std::unordered_map<tref, std::vector<tref>> classes;
	for (const auto& [node_ref, par] : parent) {
		// find representative without mutating (const method)
		tref r = node_ref;
		while (true) {
			auto it = parent.find(r);
			if (it == parent.end() || it->second == r) break;
			r = it->second;
		}
		classes[r].push_back(node_ref);
	}
	for (const auto& [rep, members] : classes)
		cb(rep, members);
}

//------------------------------------------------------------------------------
// Structurally merge two lcrs trees: where they share structure, combine node
// values via join_fn(T a, T b) -> T. Where one side is null, use mismatch_fn.
// Result is memoized per call via a local cache.
template <typename T, typename JoinFn,
          typename MismatchFn = decltype([](tref a, tref) { return a; })>
tref merge_trees(tref a, tref b, JoinFn&& join_fn,
                 MismatchFn&& mismatch_fn = {});

} // idni namespace

template <typename T>
struct std::hash<const idni::bintree<T>> {
	size_t operator()(const idni::bintree<T>& b) const noexcept {
		return static_cast<size_t>(b.hash);
	}
};

// Non-const version required by ankerl::unordered_dense (key stored by value)
template <typename T>
struct std::hash<idni::bintree<T>> {
	size_t operator()(const idni::bintree<T>& b) const noexcept {
		return static_cast<size_t>(b.hash);
	}
};

//------------------------------------------------------------------------------
// include rewriter types and predicates

#include "tree_rewriter.inc.h"

//------------------------------------------------------------------------------


#include "tree.tmpl.h"
#include "tree_traversals.tmpl.h"
#include "tree_rewriter.tmpl.h"
#endif // __IDNI__UTILITY__TREE_H__
