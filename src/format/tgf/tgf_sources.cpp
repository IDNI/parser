// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "parser.h"

// Its own object, so a client that collects the texts of a grammar links no
// grammar loader.
namespace idni {
#ifndef TAU_PARSER_NO_TGF
template struct tgf_sources<char>;
#endif // TAU_PARSER_NO_TGF
} // namespace idni
