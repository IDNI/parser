// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#include "line_server_seam.h"

namespace idni {

std::chrono::milliseconds line_server_linger_wait(
	std::chrono::milliseconds normal)
{
	return normal;
}

bool line_server_pipe_create_fails() { return false; }

} // namespace idni
