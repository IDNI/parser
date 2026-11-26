// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__FOREST_H__
#define __IDNI__PARSER__FOREST_H__
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <set>
#include <map>
#include <memory>
#include <functional>
#include <ranges>
#include <deque>
#include <sstream>
#include <unordered_set>
#include "../defs.h"
#include "tree.h"

#ifdef DEBUG
#include <cassert>
#endif

#define NO_ENTER   [](const auto&) {}
#define NO_EXIT    [](const auto&, const auto&) {}
#define NO_REVISIT [](const auto&) { return false; }
#define DO_REVISIT [](const auto&) { return true; }
#define NO_AMBIG   [](const auto&, const auto& ns) { return ns; }

namespace idni {

// shared packed parse forest (SPPF) that captures ambiguities while
// reusing shared sub structure within the forest
// parse tree extracted from graphs of the forest
// a least maximal core graph without ambiguity/repeating nodes/edges
// possibly with cycles or shared nodes.
// no cycles and no sharing implies its a tree

/**
 * @brief A structure which can contain multiple trees.
 * Nodes can have multiple sets of children where more than one set represents
 * splitting of trees meaning the part from root to the node is shared among
 * all trees splitted.
 */
template <typename NodeT>
struct forest {
	friend NodeT;

private:
	struct node_hash {
		size_t operator()(const NodeT& n) const {
			return static_cast<size_t>(n.hash);
		}
	};
	static constexpr size_t owner_bit = ~(SIZE_MAX >> 1);
	/// The forest nodes of one thread. Only that thread changes the set, so
	/// a handle on another thread changes only the count.
	struct arena {
		std::unordered_set<NodeT, node_hash> ids;
		/// The live handles, plus owner_bit while the thread lives.
		std::atomic<size_t> refs{ owner_bit };
	};
	struct arena_owner {
		arena* a = new arena;
		arena_owner() { current = a; }
		~arena_owner() {
			current = nullptr;
			if (a->refs.fetch_sub(owner_bit, std::memory_order_acq_rel)
				== owner_bit) delete a;
		}
		arena_owner(const arena_owner&) = delete;
		arena_owner& operator=(const arena_owner&) = delete;
	};
	inline static thread_local arena* current = nullptr;
	/// The arena of the calling thread. It drops its nodes when no handle
	/// points into it.
	static arena& live_arena() {
		thread_local arena_owner o;
		arena& a = *o.a;
		if (a.refs.load(std::memory_order_acquire) == owner_bit)
			a.ids.clear();
		return a;
	}
	// A release on another thread leaves the clear to the owner thread.
	static void release(arena* a) {
		const size_t left =
			a->refs.fetch_sub(1, std::memory_order_acq_rel) - 1;
		if (left == 0) delete a;
		else if (left == owner_bit && a == current) a->ids.clear();
	}

	/// Node pointer in forest
	struct nptr_t {
		friend NodeT;
		friend forest;
	private:
		/// Points to pnode
		const NodeT *id;
	public:
		std::uint64_t hash;
	private:
		/// The arena that holds *id, or null for a handle with no node.
		arena* ar = nullptr;
		nptr_t(const NodeT* _id, arena* a) : id(_id), hash(_id->hash),
			ar(a) { hold(); }
		void hold() const {
			if (ar) ar->refs.fetch_add(1, std::memory_order_relaxed);
		}
		void drop() {
			if (ar) release(ar);
			ar = nullptr, id = nullptr;
		}

	public:
		nptr_t() : id(nullptr), hash(0) {}
		nptr_t(std::nullptr_t) : nptr_t() {}
		nptr_t(const nptr_t& rhs) : id(rhs.id), hash(rhs.hash), ar(rhs.ar) {
			hold(); }
		nptr_t(const nptr_t&& rhs) : id(rhs.id), hash(rhs.hash), ar(rhs.ar) {
			hold(); }
		// did not define conversion constructor.
		// as we use NodeT::nptr_t aka NodeT::node() operator
		inline operator NodeT() const {
			DBG(assert(id != nullptr);)
			return *id;
		}
		inline const NodeT* operator->() const { return id; }
		inline nptr_t& operator=(const nptr_t& rhs) {
			return assign(rhs);
		}
		inline nptr_t& operator=(const nptr_t&& rhs) {
			return assign(rhs);
		}
		inline bool operator<(const nptr_t& rhs) const {
			if (hash == rhs.hash) {
				if(id == rhs.id)
					return false;
				else return *id < *rhs.id;
			}
			else return hash < rhs.hash;
			//return id < rhs.id;
		}
		std::size_t operator()(const nptr_t& _n) const {
			return static_cast<size_t>(_n.hash);
		}

		inline bool operator==(const nptr_t& rhs) const {
			if (hash == rhs.hash) {
				if(id == rhs.id) return true;
				else {
					if(*id == *rhs.id ) return true;

					//collision, so check if they are same
					// DBG(std::cout << "collision: " << *id <<
					// 	" and " << *rhs.id << std::endl;)
					return false;
				}
			}
			return false;
		}
		~nptr_t() {
			//DBG(std::cout <<"-"<< NodeT::nid().size() <<" "<<nc );
			//if(id){
					//DBG(std::cout<<"GCing nodes:  "<< nc-1 <<std::endl);
			drop();
					//DBG(std::cout <<"-D"<< NodeT::nid().size() <<" "<<nc) ;
			//}
		}
	private:
		nptr_t& assign(const nptr_t& rhs) {
			if (&rhs == this) return *this;
			rhs.hold();
			drop();
			id = rhs.id, hash = rhs.hash, ar = rhs.ar;
			return *this;
		}
		//inline lit<C,T> &first() const { DBG(assert(id!=0)); return id->first; }
		//inline std::array<size_t, 2>& second() const { DBG(assert(id!=0)); return id->second; }
	};
	/// The handle of the node equal to n in the arena of the calling thread.
	static nptr_t intern(const NodeT& n) {
		arena& a = live_arena();
		return nptr_t(&*a.ids.insert(n).first, &a);
	}
	/// The count of the nodes in the arena of the calling thread.
	static size_t local_size() { return live_arena().ids.size(); }
public:
	using node       = nptr_t;
	using nodes      = std::vector<node>;
	using nodes_set  = std::set<nodes>;
	using node_graph = std::map<node, nodes_set>;
	using edge       = std::pair<size_t, size_t>;

	/// A tree extracted from forst<NodeT>::graph
	struct tree {
		/// The original node extracted from a graph (forest).
		node value;
		/// A vector of tree's children - shared pointers to subtrees.
		std::vector<std::shared_ptr<struct tree>> child;
		/// Frees the subtrees with a manual stack, so a deep tree does
		/// not overflow the call stack.
		~tree();
		/// Prints the tree to a stream os. l is used for indentation level.
		std::ostream& to_print(std::ostream& os, size_t l = 0,
			std::set<size_t> skip = {}, bool nulls = false) const;
	};
	using sptree = std::shared_ptr<tree>;

	/**
	 * A least maximal core graph without ambiguity/repeating nodes/edges
	 * possibly with cycles or shared nodes. No cycles and no sharing implies its a tree.
	 */
	struct graph : public node_graph {
		static const forest forest_inst(){
			static forest sf;
			return sf;}
		/// Graph's root node.
		node root;
		/// Nodes that lead to cycle.
		std::set<node> cycles;
		/// Builds and returns a tree with nodes.
		sptree extract_trees();
		htree::sp extract_tree2();
	private:
		sptree _extract_trees(node& r, int_t choice = 0);
		htree::sp _extract_tree2(node& r);
	};
		//vector of graph with callback
	using graphv = std::vector<graph>;
	using cb_next_graph_t = std::function<bool(graph&)>;

	node_graph g;
	node rt;
	std::set<node> cycles;

	/// Returns the root node of a forest.
	node root() const;
	/// Sets the root node of a forest.
	void root(const node& n);
	/// Clears the forest by removing all its nodes.
	void clear();
	/// Returns true if the forest contains a node n.
	bool contains(const node& n) const;
	/// For a given node p sets the new set of subforests with children nodes and return it back.
	nodes_set& operator[](const node& p);
	/// For a given node p returns set of subforests with children nodes.
	const nodes_set& operator[](const node& p) const;
	/// Counts and returns a number of trees under a p node.
	size_t count_trees() const;
	/// Counts and returns a number of trees in a whole forest.
	size_t count_trees(const node& root) const;
	std::pair<size_t, size_t> count_useful_nodes(const node& root) const;

	/// Returns true if the forest is binarized, ie. each node has up to 2 children.
	bool is_binarized() const;
	/// Returns true if there exist a cycle in a g.
	template<typename TraversableT>
	bool detect_cycle(TraversableT& g) const;
	/**
	 * @brief Extracts a graph from the forest.
	 *
	 * Extracts graphs from the forest starting at a root node. For every
	 * extracted graph cb_next_graph callback is called.
	 *
	 * If unique_edge is set to true it ensures that edges in resulting graphs
	 * are unique.
	 */
	graphv extract_graphs(const node& root, cb_next_graph_t cb_next_graph,
		bool unique_edge = true) const;
	graph extract_first_graph(const node& root) const;

	using enter_t  =std::function<void(const node&)>;
	using exit_t   =std::function<void(const node&, const nodes_set&)>;
	using revisit_t=std::function<bool(const node&)>;
	using ambig_t  =std::function<nodes_set(const node&, const nodes_set&)>;

	/// Traverse method utilizes a visitor pattern.
	template <typename cb_enter_t, typename cb_exit_t = exit_t,
		typename cb_revisit_t = revisit_t, typename cb_ambig_t =ambig_t>
	bool traverse(const node& root, cb_enter_t cb_enter,
		cb_exit_t cb_exit = NO_EXIT,
		cb_revisit_t cb_revisit = NO_REVISIT,
		cb_ambig_t cb_ambig = NO_AMBIG) const;
	/// Traverse method utilizes a visitor pattern.
	template <typename cb_enter_t, typename cb_exit_t = exit_t,
		typename cb_revisit_t = revisit_t, typename cb_ambig_t =ambig_t>
	bool traverse(const node_graph& gr, const node& root,
		cb_enter_t cb_enter, cb_exit_t cb_exit = NO_EXIT,
		cb_revisit_t cb_revisit = NO_REVISIT,
		cb_ambig_t cb_ambig = NO_AMBIG, bool post_ord = false) const;
	/// Traverse method utilizes a visitor pattern.
	template <typename cb_enter_t, typename cb_exit_t = exit_t,
		typename cb_revisit_t = revisit_t, typename cb_ambig_t =ambig_t>
	bool traverse(cb_enter_t cb_enter,
		cb_exit_t cb_exit = NO_EXIT,
		cb_revisit_t cb_revisit = NO_REVISIT,
		cb_ambig_t cb_ambig = NO_AMBIG) const;

	// Build reverse adjacency index: child -> set of parent nodes.
	// O(|edges|) one-time cost. Must call before traverse_backward/predecessors.
	void build_reverse_index();

	// Invalidate reverse index (call after any structural modification).
	void invalidate_reverse_index();

	// Visit all direct predecessors of node n via cb(predecessor_node).
	template <typename cb_t>
	void predecessors(const node& n, cb_t&& cb) const;

	// Backward BFS traversal from a set of start nodes.
	// cb_enter(node) called on each visited node.
	// cb_revisit(node)->bool: return true to re-visit an already-seen node.
	template <typename cb_enter_t, typename cb_revisit_t>
	void traverse_backward(const nodes_set& starts,
	                       cb_enter_t cb_enter,
	                       cb_revisit_t cb_revisit) const;

	// Backward traversal without revisit predicate (no-revisit by default).
	template <typename cb_enter_t>
	void traverse_backward(const nodes_set& starts, cb_enter_t cb_enter) const {
		traverse_backward(starts, cb_enter, [](const node&){ return false; });
	}
	/// Replace each node with its immediate children,
	/// assuming its only one pack (unambigous)
	/// the caller to ensure the right order to avoid cyclic
	/// dependency if any. deletes from graph g as well.
	/// return true if any one of the nodes' replacement
	/// succeeds
	bool replace_nodes(graph& g, nodes& s);
	/// Counts of the last replace_nodes() call, for the parser's report
	/// counters: the nodes offered, the nodes with a replacement, and
	/// the replacements performed. Set only in a measure-counters build.
	size_t last_replace_nodes = 0;
	size_t last_replacing_nodes = 0;
	size_t last_total_replacements = 0;
	/// The work of the last extract_graphs() call: each node that its walk
	/// takes, and each entry of a state copy for an ambiguous node. Set
	/// only in a measure-counters build.
	mutable size_t last_extract_steps = 0;
	/// The work of the last extract_first_graph() call: each node that
	/// gets an id. Set only in a measure-counters build.
	mutable size_t last_first_graph_steps = 0;
	/// Replaces node 'torep' in one pass with the given nodes
	/// 'replacement' everywhere in the forest and returns true
	/// if changed. Does not care if its recursive or cyclic, its
	/// caller's responsibility to ensure
	bool replace_node(graph& g, const node& torep,const nodes& replacement);

#ifdef DEBUG
	std::ostream& print_data(std::ostream& os) const;
#endif
private:
	std::map<node, nodes> reverse_index;
	bool reverse_index_valid = false;

	template <typename cb_enter_t, typename cb_exit_t,
		typename cb_revisit_t, typename cb_ambig_t>
	bool _traverse(const node_graph& g, const node& root,
		std::set<node>& done, cb_enter_t cb_enter, cb_exit_t cb_exit,
		cb_revisit_t cb_revisit, cb_ambig_t cb_ambig, bool post_ord = false) const;
	bool _extract_graph_uniq_edge(std::map<node,size_t>& ndmap,
		std::set<edge>& done, std::vector<node>& todo, graphv& graphs,
		size_t gid, cb_next_graph_t g, bool& no_stop) const;
	bool _extract_graph_uniq_node(std::set<node>& done,
		std::vector<node>& todo, graphv& graphs, size_t gid,
		cb_next_graph_t g, bool& no_stop) const;
};

} // idni namespace
#include "forest.tmpl.h"  // template definitions for forest
#endif // __IDNI__PARSER__FOREST_H__
