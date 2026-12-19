// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include <deque>
#include <optional>
#include "forest.h"
namespace idni {

template <typename NodeT>
forest<NodeT>::tree::~tree() {
	std::vector<sptree> drop = std::move(child);
	while (!drop.empty()) {
		sptree t = std::move(drop.back());
		drop.pop_back();
		// a subtree that another owner holds stays whole
		if (t.use_count() == 1)
			for (auto& c : t->child) drop.push_back(std::move(c));
	}
}

template <typename NodeT>
std::ostream& forest<NodeT>::tree::to_print(std::ostream& os, size_t l,
	std::set<size_t> skip, bool nulls) const
{
	std::vector<std::pair<const tree*, size_t>> todo{ { this, l } };
	// one write for each indent: a deep tree prints many tabs on each line
	std::string tabs;
	while (!todo.empty()) {
		auto [t, level] = todo.back();
		todo.pop_back();
		const NodeT &v = t->value;
		if (skip.size() && v.first.nt() &&
			skip.find(v.first.n()) != skip.end())
				continue;
		if (!nulls && v.first.is_null()) continue;
		os << "\n";
		if (tabs.size() < level) tabs.resize(level, '\t');
		os.write(tabs.data(), static_cast<std::streamsize>(level));
		if (v.first.nt()) os << v.first
			<< "(" << v.first.n() << ")";
		else if (v.first.is_null()) os << "null";
		else os << v.first;
		os << "[" << v.second[0] << ", "
			<< v.second[1] << "]";
		for (auto c = t->child.rbegin(); c != t->child.rend(); ++c)
			todo.emplace_back(c->get(), level + 1);
	}
	return os;
}

template<typename NodeT>
typename forest<NodeT>::sptree forest<NodeT>::graph::extract_trees() {
	return _extract_trees(root);
}

template<typename NodeT>
typename htree::sp forest<NodeT>::graph::extract_tree2() {
	return _extract_tree2(root);

}

template <typename NodeT>
typename htree::sp forest<NodeT>::graph::_extract_tree2(
	node& r) {

	std::unordered_map<node, size_t, node> edgcount;
	edgcount.reserve(this->size());
	// A nonterminal in progress: its right sibling, the children of its
	// chosen pack, the next child from the end and the tree of the
	// children built so far.
	struct frame {
		node root;
		tref rchd;
		const nodes* kids;
		size_t i;
		tref crchd = nullptr;    // child's right child
	};
	std::vector<frame> open;
	// The tree of a node that needs no children, or nothing when the node
	// opens a frame. The children are built from right to left, so each
	// gets the tree of its right sibling.
	auto enter = [&edgcount, &open, this](const node& root, tref rchd)
		-> std::optional<tref>
	{
		if (!root->first.nt()) // leaf terminal
			return bintree<NodeT>::get(root, 0, rchd);
		auto it = this->find(root);
		// a node without children has no entry, and a null here would
		// drop the node and each right sibling
		if (it == this->end())
			return bintree<NodeT>::get(root, nullptr, rchd);
		const nodes_set& pack = it->second;
		//DBG( assert(! (pack.size()>1) ));
		if (pack.size() >= 1) {
			// select pack to traverse not already done;
			size_t& done = edgcount[root];
			if (done >= pack.size()) {
				//have fully explored before, so just return
				//non terminal with no children
				return bintree<NodeT>::get(root, nullptr, rchd);
			}
			//still an edge to children unexplored
			auto nodesit = std::next(pack.begin(),
				static_cast<std::ptrdiff_t>(done));
			done++;
			open.push_back({ root, rchd, &*nodesit, nodesit->size() });
			return std::nullopt;
		}
		return bintree<NodeT>::get((NodeT)root, nullptr, rchd);
	};
	//bintree<NodeT>::dump();
	tref tid = nullptr;
	if (auto x = enter(r, nullptr); x) tid = *x;
	while (!open.empty()) {
		frame& f = open.back();
		if (f.i == 0) {
			tref x = bintree<NodeT>::get((NodeT)f.root, f.crchd,
				f.rchd);
			open.pop_back();
			if (open.empty()) tid = x;
			else open.back().crchd = x;
			continue;
		}
		const node& c = (*f.kids)[--f.i];
		const tref crchd = f.crchd;
		if (auto x = enter(c, crchd); x) open.back().crchd = *x;
	}
	return bintree<NodeT>::geth(tid);
}


template <typename NodeT>
typename forest<NodeT>::sptree forest<NodeT>::graph::_extract_trees(
	node& r, int_t)
{
	std::deque<sptree> stk;
	sptree troot = NULL;
	troot = std::make_shared<tree>(r);
	stk.push_back(troot);
	std::map<NodeT, size_t> edgcount;
	while (!stk.empty()) {
		sptree cur = stk.back();
		stk.pop_back();
		// skip for terminal
		if (!cur->value->first.nt()) continue;
		auto fit = this->find(cur->value);
		if (fit == this->end()) continue;
		auto& ns = fit->second;
		if (!ns.size()) continue;
		auto it = ns.begin();
		if (ns.size() >= 1) {
			// select which descendants to traverse not already done;
			if (edgcount[cur->value] == ns.size()) continue;
			for (size_t i = 0; i < edgcount[cur->value]; i++, ++it);

			edgcount[cur->value]++;
		}
		for (auto& cnode : *it)
			cur->child.push_back(std::make_shared<tree>(cnode));
		// pushing in stack in reverse order to keep left to right child dfs
		stk.insert(stk.end(), cur->child.rbegin(), cur->child.rend());
	}

	return troot;
}

template <typename NodeT>
forest<NodeT>::node forest<NodeT>::root() const { return rt; }

template <typename NodeT>
void forest<NodeT>::root(const node& n) { rt = n; }

template <typename NodeT>
void forest<NodeT>::clear() { g.clear(); }

template <typename NodeT>
bool forest<NodeT>::contains(const node& n) const {
	return g.find(n) != g.end(); }

template <typename NodeT>
forest<NodeT>::nodes_set& forest<NodeT>::operator[](const node& p) {
	return g[p];
}

template <typename NodeT>
const forest<NodeT>::nodes_set& forest<NodeT>::operator[](const node& p) const {
	return g[p];
}

template <typename NodeT>
size_t forest<NodeT>::count_trees() const { return count_trees(root()); }

template <typename NodeT>
size_t forest<NodeT>::count_trees(const node& root) const {
	std::map<node, size_t> ndc;
	auto cb_exit = [&ndc](const node& croot, auto& ambset) {
		for (auto& pack : ambset) {
			size_t pkc = 1; // count of the pack
			for (auto& sym : pack)
				if (sym->first.nt() && ndc[sym] != 0) {
					size_t x = pkc * ndc[sym];
					if (pkc != 0 && x / pkc != ndc[sym]) {
						ndc[croot]=SIZE_MAX;
						return;
					}
					pkc = x;
				}
			ndc[croot] += pkc; // adding to curroot count
		}
	};
	traverse(root, NO_ENTER, cb_exit);
	return ndc[root];
}

template <typename NodeT>
std::pair<size_t, size_t> forest<NodeT>::count_useful_nodes(const node& root) const {
	size_t ntc= 0, tc = 0;
	auto cb_exit = [&ntc, &tc](const node& root, auto&) {
		if(root->first.nt()) ntc++;
		else tc++;
	};
	traverse(root, NO_ENTER, cb_exit);
	return {ntc, tc};
}

// a dfs based approach to detect cycles for
// any traversable type
template<typename NodeT>
template<typename TraversableT>
bool forest<NodeT>::detect_cycle(TraversableT& gr) const {
	std::map<NodeT, bool> inprog;
	auto cb_enter = [&inprog](const NodeT& n) {
		if (n.first.nt()) inprog[n] = true;
	};
	auto cb_revisit = [&inprog, &gr](const NodeT& n) {
		if (inprog[n] == true) gr.cycles.insert(n);
		return false;
	};
	auto cb_exit = [&inprog](const NodeT& n, auto&) {
		if (n.first.nt()) inprog[n] = false;
	};
	gr.cycles.clear();
	return traverse(gr, gr.root, cb_enter, cb_exit, cb_revisit);
}

template <typename NodeT>
bool forest<NodeT>::is_binarized() const {
	for (auto& kv : this->g) for (auto& rhs : kv.second)
		if (rhs.size() > 2) return false;
	return true;
}

template <typename NodeT>
bool forest<NodeT>::_extract_graph_uniq_node(std::set<node>& done,
	std::vector<node>& todo, graphv& graphs, size_t trid,
	cb_next_graph_t cb_next_graph, bool& no_stop) const
{
	bool ret = true;
	while (todo.size() && no_stop) {
		const node root = todo.back();
		todo.pop_back();
		MC(++last_extract_steps;)
		if (!root->first.nt()) continue;
		const auto& it = g.find(root);
		if (it == g.end() || !done.insert(root).second) continue;
		const nodes_set& packs = it->second;
		// Only a pack after the first reads the state before this node,
		// so a copy for each node would make the walk square in its size.
		graph curgraph;
		std::set<node> curdone;
		std::vector<node> curtodo;
		if (packs.size() > 1) {
			curgraph = graphs[trid], curdone = done, curtodo = todo;
			MC(last_extract_steps += curgraph.size() + curdone.size()
				+ curtodo.size();)
		}
		size_t ambpid = 0;
		for (auto& pack : packs) {
			if (ambpid == 0) {
				graphs[trid].insert({ root, { pack } });
				for (auto& node : pack) todo.push_back(node);
			} else {
				graphs.emplace_back(curgraph);
				graphs.back().insert({ root, { pack } });
				size_t ntrid = graphs.size() - 1;
				auto ntodo(curtodo);
				auto ndone(curdone);
				for (auto& node : pack) ntodo.push_back(node);
				ret &= _extract_graph_uniq_node(ndone, ntodo,
					graphs, ntrid, cb_next_graph, no_stop);
			}
			ambpid++;
		}
	}
	if (no_stop) no_stop = cb_next_graph(graphs[trid]);
	return ret;
}

template <typename NodeT>
bool forest<NodeT>::_extract_graph_uniq_edge(std::map<node, size_t>& ndmap,
	std::set<edge>& done, nodes& todo, graphv& graphs,
	size_t gid, cb_next_graph_t cb_next_graph, bool& no_stop) const
{
	bool ret = true;
	while (todo.size() && no_stop) {
		const NodeT root = todo.back();
		todo.pop_back();
		MC(++last_extract_steps;)
		if (!root.first.nt()) continue;
		const auto& it = g.find(root);
		if (it == g.end()) continue;
		const nodes_set& packs = it->second;
		// Only a pack after the first reads the state before this node,
		// so a copy for each node would make the walk square in its size.
		const bool alts = packs.size() > 1;
		graph curgraph;
		std::set<edge> curdone;
		nodes curtodo;
		if (alts) {
			curgraph = graphs[gid], curdone = done, curtodo = todo;
			MC(last_extract_steps += curgraph.size() + curdone.size()
				+ curtodo.size();)
		}
		const std::set<edge>& before = alts ? curdone : done;
		size_t rootid = ndmap[root], ambpid = SIZE_MAX; // first ++ambpid gives 0
		bool derived = false;
		for (auto& pack : packs) {
			++ambpid;
			if (before.find({ rootid, rootid + ambpid + 1 })
				!= before.end()) continue;
			if (!derived) {
				done.insert({ rootid, rootid + ambpid + 1 }),
				derived = true;
				if (graphs[gid].find(root) == graphs[gid].end())
					graphs[gid].insert( { root, { pack } });
				else graphs[gid][root].insert(pack);
				for (auto& node : pack)
					if (node->first.nt() && done.insert({
						rootid+ambpid+1, ndmap[node] })
						.second)
							todo.push_back(node);
			} else {
				auto ntodo(curtodo);
				auto ndone(curdone);
				ndone.insert({ rootid, rootid + ambpid + 1 });
				graphs.emplace_back(curgraph);
				if (graphs.back().find(root) ==
					graphs.back().end()) graphs.back()
						.insert({ root, { pack } });
				else graphs.back()[root].insert(pack);
				size_t ngid = graphs.size() - 1;
				for (auto& node : pack)
					if (node->first.nt() && ndone.insert({
						rootid+ambpid+1, ndmap[node]})
						.second)
							ntodo.push_back(node);
				ret &= _extract_graph_uniq_edge(ndmap, ndone,
					ntodo, graphs, ngid, cb_next_graph,
					no_stop);
			}
		}
	}
	if (no_stop) no_stop = cb_next_graph(graphs[gid]);
	return ret;

}

template <typename NodeT>
typename forest<NodeT>::graph forest<NodeT>::extract_first_graph(
	const node& root) const
{
	graph gs;
	gs.root = root;
	// A node gets its id and one id for each of its packs when the walk
	// reaches it, so a call reads only the subgraph of the root.
	struct entry { size_t id; typename node_graph::const_iterator git; };
	std::unordered_map<node, entry, node> ndmap;
	std::unordered_set<edge> de;
	size_t next_id = 0;
	MC(last_first_graph_steps = 0;)
	auto entry_of = [&](const node& n) -> const entry& {
		auto [it, added] = ndmap.try_emplace(n);
		if (added) {
			MC(++last_first_graph_steps;)
			auto git = this->g.find(n);
			it->second = { next_id, git };
			next_id += 1 + (git == this->g.end()
				? 0 : git->second.size());
		}
		return it->second;
	};
	// each entry keeps its graph position, so a pop needs no search
	std::vector<std::pair<node, entry>> todo;
	auto push = [&](const node& n, const entry& e) {
		if (e.git != this->g.end() && e.git->second.size())
			todo.emplace_back(n, e);
	};
	if (auto git = this->g.find(root);
		git != this->g.end() && git->second.size())
			push(root, entry_of(root));
	while (todo.size()) {
		auto [crt, ce] = std::move(todo.back());
		todo.pop_back();
		auto &packs = ce.git->second;
		size_t rid = ce.id, ambpid = SIZE_MAX; // first ++ambpid gives 0
		for(auto& nextp : packs) {
			ambpid++;
			if( de.insert({rid, rid + ambpid + 1}).second) {
				// coming back from different edge adds a pack
				gs.try_emplace(crt).first->second.insert(nextp);
				for (auto& nd: nextp) {
					if (!nd->first.nt()) continue;
					const entry& e = entry_of(nd);
					if (de.insert({rid + ambpid + 1, e.id})
						.second) push(nd, e);
				}
				break;  // first graph needed only, so break out
			}
		}
	}
	return gs;
}

template <typename NodeT>
typename forest<NodeT>::graphv forest<NodeT>::extract_graphs(
	const node& root, cb_next_graph_t cb_next_graph, bool unique_edge) const
{
	graphv graphs;
	std::set<node> dn;
	std::set<edge> de;
	nodes todo;
	todo.push_back(root);
	graphs.emplace_back();
	graphs.back().root = root;
	std::map<node, size_t> ndmap;
	size_t id = 0;
	for (auto& it : g) {
		ndmap[it.first] = id++;
		id += it.second.size(); // ambig node ids;
	}
	bool no_stop = true;
	MC(last_extract_steps = 0;)
	if (unique_edge) _extract_graph_uniq_edge(ndmap, de, todo, graphs, 0,
						cb_next_graph, no_stop);
	else _extract_graph_uniq_node(dn, todo, graphs,0,cb_next_graph,no_stop);
	return graphs;
}

template <typename NodeT>
template <typename cb_enter_t, typename cb_exit_t,
	typename cb_revisit_t, typename cb_ambig_t>
bool forest<NodeT>::traverse(cb_enter_t cb_enter, cb_exit_t cb_exit,
	cb_revisit_t cb_revisit, cb_ambig_t cb_ambig) const
{
	return traverse(root(), cb_enter, cb_exit, cb_revisit,cb_ambig);
}

template <typename NodeT>
template <typename cb_enter_t, typename cb_exit_t,
	typename cb_revisit_t, typename cb_ambig_t>
bool forest<NodeT>::traverse(const node& root, cb_enter_t cb_enter,
	cb_exit_t cb_exit, cb_revisit_t cb_revisit, cb_ambig_t cb_ambig) const
{
	std::set<node> done;
	return _traverse(this->g, root, done, cb_enter, cb_exit, cb_revisit,
		cb_ambig);
}

template <typename NodeT>
template <typename cb_enter_t, typename cb_exit_t,
	typename cb_revisit_t, typename cb_ambig_t>
bool forest<NodeT>::traverse(const node_graph& gr, const node& root,
	cb_enter_t cb_enter, cb_exit_t cb_exit,
	cb_revisit_t cb_revisit, cb_ambig_t cb_ambig, bool post_ord) const
{
	std::set<node> done;
	return _traverse(gr, root, done, cb_enter, cb_exit, cb_revisit,
		cb_ambig, post_ord);
}

template <typename NodeT>
template <typename cb_enter_t, typename cb_exit_t,
	typename cb_revisit_t, typename cb_ambig_t>
bool forest<NodeT>::_traverse(const node_graph& g, const node& root,
	std::set<node>& done, cb_enter_t cb_enter, cb_exit_t cb_exit,
	cb_revisit_t cb_revisit, cb_ambig_t cb_ambig, bool post_ord) const
{
	// A node in progress: its chosen packs, the current pack, the next
	// child in visit order and the result of its children. A deque keeps
	// each frame in place, so the pack iterator stays valid.
	struct frame {
		node root;
		// the packs of root in the graph, or own when cb_ambig chose them
		const nodes_set* chosen;
		nodes_set own{};
		typename nodes_set::const_iterator pack{};
		size_t i = 0;
		bool ret = true;
	};
	static const nodes_set no_packs;
	std::deque<frame> open;
	// Open a node, or give false for a nonterminal outside the graph.
	auto start = [&](const node& n) -> std::optional<bool> {
//#define DEBUG_TRAVERSE
#ifdef DEBUG_TRAVERSE
		std::cout << "enter: \t\t" << n->first.to_std_string() << "\n";
		std::cout << "\t" << (n->first.nt() ? "NT" : " T") << " ";
		if (n->first.nt()) std::cout << "n: " << n->first.n()
			<< " `" << n->first.to_std_string();
		else std::cout << "t: `" << to_std_string(n->first.t()) << "`";
		std::cout << "\n";
#endif
		const nodes_set* pack = &no_packs;
		if (n->first.nt()) {
			auto it = g.find(n);
			if (it == g.end()) return false;
			pack = &it->second;
		}
		if (!post_ord) cb_enter(n), done.insert(n);
		open.push_back({ n, pack });
		frame& f = open.back();
		if (pack->size() > 1) f.own = cb_ambig(n, *pack), f.chosen = &f.own;
		f.pack = f.chosen->begin();
		return std::nullopt;
	};
	if (auto r = start(root); r) return *r;
	bool ret = true;
	while (!open.empty()) {
		frame& f = open.back();
		if (f.pack == f.chosen->end()) {
#ifdef DEBUG_TRAVERSE
			std::cout << "exit: \t" << f.root->first.to_std_string() << "\n";
#endif
			if (post_ord) cb_enter(f.root), done.insert(f.root);
			cb_exit(f.root, *f.chosen);
			const bool r = f.ret;
			open.pop_back();
			if (open.empty()) ret = r;
			else open.back().ret &= r;
			continue;
		}
		const nodes& ns = *f.pack;
		if (f.i == ns.size()) {
			++f.pack, f.i = 0;
			continue;
		}
		const node& chd = post_ord ? ns[ns.size() - 1 - f.i] : ns[f.i];
		++f.i;
		if (done.find(chd) == done.end() || cb_revisit(chd))
			if (auto r = start(chd); r) open.back().ret &= *r;
	}
	return ret;
}

template <typename NodeT>
bool forest<NodeT>::replace_nodes(graph& gr, nodes& s) {

	MC(last_replace_nodes = s.size();)

	std::unordered_map<node, nodes, node> replmap;
	replmap.reserve(s.size());
	//Build replacement map and check for direct cycles
	for (node& n : s) {
		auto git = gr.find(n);
		if (git != gr.end() ) {
			DBG(assert(!git->second.empty()));
			auto& repl = *(git->second.begin());
			for (auto& r : repl) {
				if ( n == r ) {
					DBG(std::cout << "skipping replace: has direct cycle at " << NodeT(n) << "\n";)
					return false;
				}
			}
			replmap[n] = repl;
		}
	}
	MC(last_replacing_nodes = replmap.size();)

	bool gchange = false;
	MC(size_t total_replacements = 0;)
	std::set<node> cleanup;

	// Writes rhs into out with every replaceable node expanded, nested
	// ones included. A node already open on the stack stays as it is.
	// The set of open nodes keeps the check constant on a deep chain. Each
	// expand empties it, and a clear() would write all its buckets again.
	struct frame { const nodes* vec; size_t i; };
	std::vector<frame> stack;
	nodes open;
	std::unordered_set<node, node> open_set;
	auto expand = [&](const nodes& rhs, nodes& out) {
		DBG(assert(stack.empty() && open.empty() && open_set.empty());)
		stack.push_back({ &rhs, 0 });
		while (!stack.empty()) {
			frame& fr = stack.back();
			if (fr.i >= fr.vec->size()) {
				stack.pop_back();
				if (!open.empty())
					open_set.erase(open.back()), open.pop_back();
				continue;
			}
			const node& cur = (*fr.vec)[fr.i++];
			auto it = replmap.find(cur);
			if (it == replmap.end() || open_set.contains(cur)) {
				out.push_back(cur);
				continue;
			}
			MC(total_replacements++);
			cleanup.insert(cur);
			open.push_back(cur);
			open_set.insert(cur);
			stack.push_back({ &it->second, 0 });
		}
	};

	// A replaced node leaves the graph, so its own rhs is not expanded.
	for (auto& [lhs, rhs_set] : gr) {
		if (!(lhs == gr.root) && replmap.find(lhs) != replmap.end())
			continue;
		std::set<nodes> updated_rhs_set;
		for (const auto& rhs : rhs_set) {
			nodes newrhs;
			expand(rhs, newrhs);
			updated_rhs_set.insert(std::move(newrhs));
		}
		if (!updated_rhs_set.empty()) {
			rhs_set = std::move(updated_rhs_set);
			gchange = true;
		}
	}

	// Cleanup replaced nodes from graph
	for (const auto& n : cleanup) {
		gr.erase(n);
	}

	MC(last_total_replacements = total_replacements;)
	// gr was mutated in place; predecessors()/traverse_backward() would
	// otherwise walk a stale index.
	if (gchange) invalidate_reverse_index();
	return gchange;
}

template <typename NodeT>
bool forest<NodeT>::replace_node(graph& g, const node& torepl,
	const nodes& repl)
{
	bool gchange = false;
	//return false if torepl is in repl to avoid infinite loop
	for (auto& n : repl) if (n == torepl) return false;
	for (auto& kv : g)
		for (auto rhs_it = kv.second.begin();
				rhs_it != kv.second.end(); rhs_it++)
		{
			//std::cout << "\n comparing" <<torepl.first << "with ";
			auto newrhs = *rhs_it;
			bool lchange = false;
			//keep replacing torepl's any occurence in the newrhs

				size_t rpos = 0;
				for ( ; rpos < newrhs.size(); ) {
					//std::cout<< newrhs.at(rpos).first <<std::endl;
					if (newrhs.at(rpos) == torepl) {
						// std::cout<<"making change" << std::endl;
						//erase the current torepl from rpos position
						auto inspos = newrhs.erase(
							newrhs.begin() + rpos);
						//do replacement at its new position
						inspos = newrhs.insert(inspos,
							repl.begin(),
							repl.end());
						rpos = (inspos - newrhs.begin()) + repl.size();
						/*
						for (auto& v : newrhs)
							std::cout << v.first ;
						std::cout << std::endl;
						std::cout<<"done making change\n";
						*/
						lchange = true;
					}
					else rpos++;
				}

			if (lchange) {
				//std::cout<<"making change2" << std::endl;
				rhs_it = kv.second.erase(rhs_it);
				rhs_it = kv.second.insert(rhs_it, newrhs);
				gchange = true;
				/*std::cout<<"done making change2" << std::endl;
				for (auto& v : *rhs_it)
					std::cout << v.first ;
				std::cout << std::endl;
				*/
			}
		}
	if (gchange) invalidate_reverse_index();
	return gchange;
}

template <typename NodeT>
void forest<NodeT>::build_reverse_index() {
	reverse_index.clear();
	for (auto& [parent, children_sets] : g)
		for (auto& child_nodes : children_sets)
			for (auto& child : child_nodes)
				reverse_index[child].push_back(parent);
	reverse_index_valid = true;
}

template <typename NodeT>
void forest<NodeT>::invalidate_reverse_index() {
	reverse_index.clear();
	reverse_index_valid = false;
}

template <typename NodeT>
template <typename cb_t>
void forest<NodeT>::predecessors(const node& n, cb_t&& cb) const {
	assert(reverse_index_valid);
	auto it = reverse_index.find(n);
	if (it != reverse_index.end())
		for (auto& parent : it->second)
			cb(parent);
}

template <typename NodeT>
template <typename cb_enter_t, typename cb_revisit_t>
void forest<NodeT>::traverse_backward(const nodes_set& starts,
	cb_enter_t cb_enter, cb_revisit_t cb_revisit) const
{
	assert(reverse_index_valid);
	std::set<node> visited;
	std::deque<node> queue;
	for (auto& pack : starts)
		for (auto& n : pack)
			if (visited.insert(n).second)
				queue.push_back(n);
	while (!queue.empty()) {
		node n = queue.front();
		queue.pop_front();
		cb_enter(n);
		auto it = reverse_index.find(n);
		if (it != reverse_index.end())
			for (auto& parent : it->second)
				if (visited.find(parent) == visited.end() || cb_revisit(parent))
					if (visited.insert(parent).second)
						queue.push_back(parent);
	}
}

#ifdef DEBUG
template <typename NodeT>
std::ostream& forest<NodeT>::print_data(std::ostream& os) const {
	os << "number of nodes: " << g.size() << std::endl;
	for (const auto& n : g) {
		os << n.first->first.to_std_string() << "\n";
		for (const auto& p : n.second) {
			os << "\t";
			for (const auto& c : p)
				os << " `" << c->first.to_std_string() << "`";
			os << "\n";
		}
	}
	return os;
}
#endif

} // idni namespace
