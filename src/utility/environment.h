// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__ENVIRONMENT_H__
#define __IDNI__PARSER__UTILITY__ENVIRONMENT_H__

#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "diagnostics.h"
#include "win_args.h"
#include "../parser_strings.h"

namespace idni {

/// Returns an empty optional when unset, an empty string when set and empty,
/// or an error report when the read fails or the name contains a NUL.
inline diagnostics::result<std::optional<std::string>> env_value(
	std::string_view name)
{
	diagnostics::result<std::optional<std::string>> result;
	if (name.find('\0') != std::string_view::npos) {
		result.error(diagnostics::code::runtime_error,
			parser_strings::messages::option_env_read_failed,
			{ { parser_strings::label::name, std::string(name) } });
		return result;
	}
	const std::string terminated_name(name);
#ifdef _WIN32
	// The CRT environment cannot hold an empty value and the Win32 block can,
	// so MSVC and MinGW both read the block. The W call gives UTF-8 with
	// each code page.
	const std::wstring wide_name = win_widen(terminated_name);
	std::wstring value;
	for (DWORD size = 0;;) {
		::SetLastError(ERROR_SUCCESS);
		const DWORD n = ::GetEnvironmentVariableW(wide_name.c_str(),
			size ? value.data() : nullptr, size);
		if (n == 0) {
			const DWORD last_error = ::GetLastError();
			if (last_error == ERROR_ENVVAR_NOT_FOUND)
				return std::move(result).with_value(std::nullopt);
			if (last_error != ERROR_SUCCESS) {
				result.error(diagnostics::code::runtime_error,
					parser_strings::messages::option_env_read_failed,
					{ { parser_strings::label::name, std::string(name) } });
				return result;
			}
			return std::move(result).with_value(std::string{});
		}
		if (n < size) {
			value.resize(n);
			return std::move(result).with_value(wide_to_utf8(value));
		}
		// Here n is the size with the NUL. A value that grows meanwhile
		// needs one more round.
		size = n;
		value.assign(size, L'\0');
	}
#else
	const char* raw = std::getenv(terminated_name.c_str());
	if (!raw)
		return std::move(result).with_value(std::nullopt);
	return std::move(result).with_value(std::string(raw));
#endif
}

} // namespace idni

#endif
