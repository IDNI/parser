// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__SECRET_PROMPT_H__
#define __IDNI__PARSER__UTILITY__SECRET_PROMPT_H__

#include <string_view>

#include "diagnostics.h"
#include "secret_bytes.h"

namespace idni {

/// Read one line of a secret from the terminal into secret_bytes: no
/// echo, no history, the line end is dropped. A stdin that is no
/// terminal reads one line as it is. The value is empty at the end of
/// the input. The prompt goes to stderr, then one line end after the
/// input. A Windows console gives the secret as UTF-8.
///
/// On POSIX, SIGINT, SIGTERM, SIGHUP or SIGQUIT during the read gives the
/// echo back and the error answer_cancelled. Then the signal acts as the
/// program set it, so a default action ends the process. On Windows,
/// Ctrl+C gives the echo back, then the console control handlers of the
/// program run.
///
/// Call it from one thread at a time.
///
/// A stdin that is no terminal is read through the stdio buffer, so the
/// order with earlier reads stays. That buffer is not wiped, so give a
/// secret through a terminal where the memory matters.
///
/// A line longer than @p max_size bytes gives the error secret_too_long
/// with the limit in label::limit. The rest of that line is read and
/// dropped, so it does not reach the next read.
///
/// No page for the secret gives the error out_of_memory after the line
/// end, with the bytes wiped.
diagnostics::result<secret_bytes> read_secret(std::string_view prompt,
	size_t max_size = 4096);

} // namespace idni

#include "secret_prompt.tmpl.h"

#endif // __IDNI__PARSER__UTILITY__SECRET_PROMPT_H__
