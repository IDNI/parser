// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

#ifndef __IDNI__PARSER__BUILD_STAMP_H__
#define __IDNI__PARSER__BUILD_STAMP_H__

// The values come from one source file that CMake generates. Only that file
// changes with a commit, so each other compile keeps its ccache entry.
namespace idni::tauparser {

const char* git_described();
const char* git_commit_hash();
const char* git_branch();
const char* commit_date();
/// "TGF version <version> (<commit hash>)"
const char* full_version();

} // namespace idni::tauparser

#endif // __IDNI__PARSER__BUILD_STAMP_H__
