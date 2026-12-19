// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__WAIT_H__
#define __IDNI__PARSER__UTILITY__WAIT_H__

#include <chrono>

#include "diagnostics.h"

namespace idni {

/// Waits for at least @p time, also in the browser. A @p time below zero or
/// above @p limit gives code::out_of_range. docs/wait.md gives the wait of
/// each build and the labels of the error.
diagnostics::result<void> wait_for(std::chrono::milliseconds time,
	std::chrono::milliseconds limit);

} // namespace idni

#include "wait.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__WAIT_H__
