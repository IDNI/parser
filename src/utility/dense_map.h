// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__DENSE_MAP_H__
#define __IDNI__PARSER__UTILITY__DENSE_MAP_H__

#include <cstddef>
#include <memory>
#include <utility>

namespace idni {

/// Gives an ankerl map room for one more element. A growth in place frees the
/// buckets before it allocates new ones, and a move of a map allocates too.
/// So a new map takes the values after its allocation, and the pointers swap.
template <typename M>
void reserve_one_more(std::unique_ptr<M>& m) {
	const auto room = static_cast<std::size_t>(
		static_cast<float>(m->bucket_count()) * m->max_load_factor());
	if (m->size() < room) return;
	auto grown = std::make_unique<M>();
	grown->reserve(m->size() + 1);
	grown->replace(std::move(*m).extract());
	m.swap(grown);
}

} // namespace idni

#endif // __IDNI__PARSER__UTILITY__DENSE_MAP_H__
