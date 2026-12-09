// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "parser.h"

namespace idni {

template struct grammar<char, char>;
template struct grammar<char, char32_t>;
template class parser<char, char>;
template class parser<char, char32_t>;
template class parser<char32_t, char32_t>;
template struct lr0_recognizer<char, char>;
template struct lr0_recognizer<char, char32_t>;
template struct lr0_recognizer<char32_t, char32_t>;

} // namespace idni
