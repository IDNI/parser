// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__DEFS_H__
#define __IDNI__PARSER__DEFS_H__

#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <functional>
#ifdef DEBUG
#	if !defined(_MSC_VER)
#		include <cxxabi.h>     // unmangle symbol names for debugging
#	endif
#endif

#include "utility/hashing.h"

namespace idni {

using int_t = int32_t;

} // idni namespace

#ifdef DEBUG
#	include <cassert>
#	define DBG(x) x
#else
#	define DBG(x)
#endif
#if defined(TAU_PARSER_MEASURE)
#	ifndef TAU_PARSER_MEASURE_SCOPES
#		define TAU_PARSER_MEASURE_SCOPES
#	endif
#	ifndef TAU_PARSER_MEASURE_COUNTERS
#		define TAU_PARSER_MEASURE_COUNTERS
#	endif
#endif

#ifdef TAU_PARSER_MEASURE_SCOPES
#	define MS(x) x
#else
#	define MS(x)
#endif

#ifdef TAU_PARSER_MEASURE_COUNTERS
#	define MC(x) x
#else
#	define MC(x)
#endif

// A function of the library compiles one time in the library, but in each
// unit of a header-only build.
#ifdef TAU_PARSER_BUILD_HEADER_ONLY
#	define TAU_PARSER_LIB_INLINE inline
#else
#	define TAU_PARSER_LIB_INLINE
#endif

#define DBGP(x) if (debug) { x }
#define DEBUG_POS_FROM 0
#define DEBUG_POS_TO   0
//if DEBUG_POS_TO > 0 show debugging information only for a given position range

#define tdiff(start, end) ((double(end - start) / CLOCKS_PER_SEC) * 1000)
#define emeasure_time_start(start, end) clock_t end, start = clock()
#define emeasure_time_end_to(start, end, os) end = clock(), os << std::fixed <<\
	std::setprecision(2) << tdiff(start, end) << " ms"
#define emeasure_time_end(start, end) emeasure_time_end_to(start, end,std::cout)

//-----------------------------------------------------------------------------

#include "tau_parser_version_license.h" // include generated version and license constants

#endif // __IDNI__PARSER__DEFS_H__
