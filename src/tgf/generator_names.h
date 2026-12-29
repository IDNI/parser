// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__TGF__GENERATOR_NAMES_H__
#define __IDNI__PARSER__TGF__GENERATOR_NAMES_H__

#include <algorithm>
#include <array>
#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace idni {

/// True for a C++26 keyword or alternative token, which cannot name an
/// enumerator.
inline bool is_cpp_keyword(std::string_view s) {
	// sorted, for the binary search
	static constexpr std::array<std::string_view, 93> words = {
		"alignas", "alignof", "and", "and_eq", "asm", "auto",
		"bitand", "bitor", "bool", "break", "case", "catch", "char",
		"char16_t", "char32_t", "char8_t", "class", "co_await",
		"co_return", "co_yield", "compl", "concept", "const",
		"const_cast", "consteval", "constexpr", "constinit",
		"continue", "contract_assert", "decltype", "default",
		"delete", "do", "double", "dynamic_cast", "else", "enum",
		"explicit", "export", "extern", "false", "float", "for",
		"friend", "goto", "if", "inline", "int", "long", "mutable",
		"namespace", "new", "noexcept", "not", "not_eq", "nullptr",
		"operator", "or", "or_eq", "private", "protected", "public",
		"register", "reinterpret_cast", "requires", "return",
		"short", "signed", "sizeof", "static", "static_assert",
		"static_cast", "struct", "switch", "template", "this",
		"thread_local", "throw", "true", "try", "typedef", "typeid",
		"typename", "union", "unsigned", "using", "virtual", "void",
		"volatile", "wchar_t", "while", "xor", "xor_eq"
	};
	return std::binary_search(words.begin(), words.end(), s);
}

/// The base of a generated name for the rule @p id with the name @p n. C++
/// reserves a name with `__` or with a leading `_`.
inline std::string rule_word(const std::string& n, std::size_t id) {
	if (n.starts_with('_') || n.find("__") != std::string::npos)
		return "rule_" + std::to_string(id);
	return n;
}

class generator_names {
public:
	void reset(std::set<std::string> seed) {
		names_ = std::move(seed);
	}

	std::string take(const std::string& want) {
		std::string n = want;
		for (std::size_t k = 0; names_.contains(n) || is_cpp_keyword(n); ++k)
			n = want + "_" + std::to_string(k);
		names_.insert(n);
		return n;
	}

	/// A free name for @p want with no `__`, also after a suffix
	std::string take_plain(const std::string& want) {
		std::string n = take(fold(want));
		while (n.find("__") != std::string::npos) n = take(fold(n));
		return n;
	}

private:
	static std::string fold(std::string s) {
		for (std::size_t i; (i = s.find("__")) != std::string::npos;)
			s.erase(i, 1);
		return s;
	}

	std::set<std::string> names_;
};

} // idni namespace
#endif // __IDNI__PARSER__TGF__GENERATOR_NAMES_H__
