// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "parser.h"

// Its own object, so a program with no tgf use links no grammar loader.
namespace idni {
#ifndef TAU_PARSER_NO_TGF
template struct tgf<char, char>;
template struct tgf<char, char32_t>;
#endif // TAU_PARSER_NO_TGF
} // namespace idni
