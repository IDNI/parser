// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__UTILITY__TEMP_FILE_TMPL_H__
#define __IDNI__PARSER__UTILITY__TEMP_FILE_TMPL_H__

#include <string>
#include <utility>

#include "temp_file.h"
#include "filesystem.h"

namespace idni::fs {

inline temp_file::temp_file(temp_file&& o) noexcept
	: file_(std::move(o.file_)), path_(std::move(o.path_)), owns_(o.owns_)
{
	o.owns_ = false;
}

inline temp_file& temp_file::operator=(temp_file&& o) noexcept {
	if (this != &o) {
		remove_owned();
		file_ = std::move(o.file_);
		path_ = std::move(o.path_);
		owns_ = o.owns_;
		o.owns_ = false;
	}
	return *this;
}

inline temp_file::~temp_file() { remove_owned(); }

inline const std::string& temp_file::path() const { return path_; }

inline void temp_file::remove_owned() noexcept {
	// A destructor cannot return a report, so a failing unlink here goes unreported.
	if (std::exchange(owns_, false)) (void)detail::unlink_error(file_);
}

inline diagnostics::result<temp_file> temp_file::create(
	const std::string& prefix, const std::string& content)
{
	return temp_filename(prefix).and_then(
		[&content](fs::path p) -> diagnostics::result<temp_file>
	{
		// t owns the file before the next allocation, so its destructor
		// deletes the file after a throw or a failing write.
		temp_file t;
		t.file_ = std::move(p);
		t.owns_ = true;
		t.path_ = to_utf8(t.file_);
		return write(t.file_, content).and_then(
			[&t](bool) -> diagnostics::result<temp_file>
		{
			diagnostics::result<temp_file> r;
			return r.with_value(std::move(t));
		});
	});
}

} // namespace idni::fs

#endif // __IDNI__PARSER__UTILITY__TEMP_FILE_TMPL_H__
