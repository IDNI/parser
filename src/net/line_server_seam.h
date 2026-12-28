// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__NET__LINE_SERVER_SEAM_H__
#define __IDNI__PARSER__NET__LINE_SERVER_SEAM_H__

#include <chrono>

namespace idni {

// On Windows the shipped net library links line_server_seam.cpp, and its
// test copy links the fault unit of tests/net. So line_server.cpp compiles
// once for both.
std::chrono::milliseconds line_server_linger_wait(
	std::chrono::milliseconds normal);
bool line_server_pipe_create_fails();

} // namespace idni

#endif // __IDNI__PARSER__NET__LINE_SERVER_SEAM_H__
