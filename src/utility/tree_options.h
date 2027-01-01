// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__UTILITY__TREE_OPTIONS_H__
#define __IDNI__UTILITY__TREE_OPTIONS_H__

#include <algorithm>
#include <mutex>
#include <vector>

#include "options.h"
#include "tree.h"

namespace idni {

// cl leaves the guard of a static in progress when its aggregate init throws
#if defined(_MSC_VER) && !defined(__clang__)
__declspec(noinline)
#endif
inline option_set make_tree_option_set() {
	return { .options = {
		{ "tree-lock", "tree", false,
			"lock the tree store for trees of more than one thread; "
			"turn it on at the start, before a second thread starts" },
	} };
}

/// The options of the tree store.
inline const option_set& tree_option_set() {
	static const option_set v = make_tree_option_set();
	return v;
}

/// Declare tree_option_set() in @p repo and bind tree-lock to
/// tree_store_lock. A second call for one repository changes nothing. After
/// any thread destroys it, a new repository at its address binds again.
inline diagnostics::result<void> bind_tree_options(
	options_repository& repo = options())
{
	// One list for all threads, because any thread can destroy a bound
	// repository. It lives to the end of the process, because a repository
	// can detach after the function statics are destroyed.
	static auto& bound_mu = *new std::mutex;
	static auto& bound = *new std::vector<const options_repository*>;
	std::lock_guard lock(bound_mu);
	diagnostics::result<void> r;
	if (std::ranges::find(bound, &repo) != bound.end()) return r;
	if (!r.merge_ok(repo.declare(tree_option_set()))) return r;
	r.merge(repo.bind("tree-lock", tree_store_lock));
	bound.push_back(&repo);
	repo.add_detach(&tree_store_lock, [&repo] {
		std::lock_guard detach_lock(bound_mu);
		std::erase(bound, &repo);
	});
	return r;
}

} // namespace idni

#endif // __IDNI__UTILITY__TREE_OPTIONS_H__
