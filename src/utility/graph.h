// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__GRAPH_H__
#define __IDNI__PARSER__UTILITY__GRAPH_H__

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace idni {

struct graph_edge { size_t to; bool neg; };

/// The strongly connected component of each node (Kosaraju, explicit stacks).
inline std::vector<size_t> components(
	const std::vector<std::vector<graph_edge>>& out)
{
	const size_t nn = out.size();
	std::vector<std::vector<size_t>> in(nn);
	for (size_t v = 0; v != nn; ++v)
		for (const graph_edge& e : out[v]) in[e.to].push_back(v);
	// Kosaraju with explicit stacks: finish order, then components on the
	// reversed graph
	std::vector<size_t> order, comp(nn, SIZE_MAX);
	std::vector<bool> seen(nn, false);
	for (size_t s = 0; s != nn; ++s) {
		if (seen[s]) continue;
		std::vector<std::pair<size_t, size_t>> st{ { s, 0 } };
		seen[s] = true;
		while (!st.empty()) {
			auto& [v, i] = st.back();
			if (i < out[v].size()) {
				size_t w = out[v][i++].to;
				if (!seen[w]) seen[w] = true, st.push_back({ w, 0 });
			} else order.push_back(v), st.pop_back();
		}
	}
	size_t ncomp = 0;
	for (size_t k = order.size(); k-- > 0; ) {
		if (comp[order[k]] != SIZE_MAX) continue;
		std::vector<size_t> st{ order[k] };
		comp[order[k]] = ncomp;
		while (!st.empty()) {
			size_t v = st.back();
			st.pop_back();
			for (size_t w : in[v])
				if (comp[w] == SIZE_MAX) comp[w] = ncomp,
					st.push_back(w);
		}
		++ncomp;
	}
	return comp;
}

/// True for each component that holds a negated edge.
inline std::vector<bool> negated_cycles(
	const std::vector<std::vector<graph_edge>>& out,
	const std::vector<size_t>& comp)
{
	size_t ncomp = 0;
	for (size_t c : comp)
		if (c != SIZE_MAX && c >= ncomp) ncomp = c + 1;
	std::vector<bool> cyclic(ncomp, false);
	for (size_t v = 0; v != out.size(); ++v)
		for (const graph_edge& e : out[v])
			if (e.neg && comp[v] == comp[e.to]) cyclic[comp[v]] = true;
	return cyclic;
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__GRAPH_H__
