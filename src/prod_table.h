// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__PROD_TABLE_H__
#define __IDNI__PARSER__PROD_TABLE_H__

#include <cstddef>
#include <cstdint>

namespace idni {

/// A generated grammar table as plain data, so its object holds no function
/// of the parser. prods_from_table() builds the productions from it.
struct prod_table {
	/// A production: head, guard (0, or its index in guards + 1), conjuncts.
	/// A conjunct: kind (bit 0 negation, then the lookahead), the count of
	/// literals, the literals: each an index over prod_table_kind_bits.
	const std::uint32_t* cells;
	std::size_t size;
	const char* const* guards;
	std::size_t guards_size;
};

inline constexpr std::uint32_t prod_table_kind_bits = 2;
inline constexpr std::uint32_t prod_table_kind_mask = 3;
/// A nonterminal literal: the index is the nonterminal id.
inline constexpr std::uint32_t prod_table_nonterminal = 0;
/// A terminal literal: the index is the index in terminals().
inline constexpr std::uint32_t prod_table_terminal = 1;
/// The null literal: the index is 0.
inline constexpr std::uint32_t prod_table_null = 2;

} // idni namespace

#endif // __IDNI__PARSER__PROD_TABLE_H__
