// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "parser.h"
#include "parser.impl.h"
#include "recoders.impl.h"

namespace idni {

template struct grammar<char, char>;
template struct grammar<char, char32_t>;
template struct grammar<char32_t, char32_t>;
template class parser<char, char>;
template class parser<char, char32_t>;
template class parser<char32_t, char32_t>;
template struct lr0_recognizer<char, char>;
template struct lr0_recognizer<char, char32_t>;
template struct lr0_recognizer<char32_t, char32_t>;
template struct prods<char, char>;
template struct prods<char, char32_t>;
template struct prods<char32_t, char32_t>;
template prods<char, char> prods_from_table<char, char>(const prod_table&,
	const std::vector<char>&, nonterminals<char, char>&,
	diagnostics::report*);
template prods<char, char32_t> prods_from_table<char, char32_t>(
	const prod_table&, const std::vector<char32_t>&,
	nonterminals<char, char32_t>&, diagnostics::report*);
template prods<char32_t, char32_t> prods_from_table<char32_t, char32_t>(
	const prod_table&, const std::vector<char32_t>&,
	nonterminals<char32_t, char32_t>&, diagnostics::report*);
template char_class_fns<char> predefined_char_classes<char, char>(
	const std::vector<std::string>&, nonterminals<char, char>&,
	diagnostics::report*);
template char_class_fns<char> predefined_char_classes<char, char>(
	const std::vector<std::string>&,
	const std::map<std::string, std::string>&, nonterminals<char, char>&,
	diagnostics::report*);
template char_class_fns<char32_t> predefined_char_classes<char, char32_t>(
	const std::vector<std::string>&, nonterminals<char, char32_t>&,
	diagnostics::report*);
template char_class_fns<char32_t> predefined_char_classes<char, char32_t>(
	const std::vector<std::string>&,
	const std::map<std::string, std::string>&,
	nonterminals<char, char32_t>&, diagnostics::report*);
template char_class_fns<char32_t> predefined_char_classes<char32_t, char32_t>(
	const std::vector<std::string>&, nonterminals<char32_t, char32_t>&,
	diagnostics::report*);
template char_class_fns<char32_t> predefined_char_classes<char32_t, char32_t>(
	const std::vector<std::string>&,
	const std::map<std::string, std::string>&,
	nonterminals<char32_t, char32_t>&, diagnostics::report*);

} // namespace idni
