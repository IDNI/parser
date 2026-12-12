// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

// The Asio users of the net library use the same Windows version, so this
// unit compiles the same Asio code that their declarations name.
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#endif

#include <boost/asio/impl/src.hpp>
#include <boost/asio/ssl/impl/src.hpp>
#include <boost/beast/src.hpp>
