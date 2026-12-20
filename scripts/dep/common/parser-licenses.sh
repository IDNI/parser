#!/bin/bash
# The license texts of a parser package. The parser producers source this
# file, and tests/parser-licenses-self-check.sh drives it.

DEP_PARSER_LICENSE_FILES="LICENSE.md NOTICE.txt"

# dep_parser_install_licenses <tag> <source> <prefix> <name>
# Copy each license text of the parser source to <prefix>/share/licenses/<name>.
# A consumer can take only share/licenses, so a missing text stops the producer.
dep_parser_install_licenses() {
	local tag="$1" source="$2" prefix="$3" name="$4" file dest
	dest="${prefix}/share/licenses/${name}"
	for file in $DEP_PARSER_LICENSE_FILES; do
		if [ ! -f "${source}/${file}" ]; then
			echo "${tag}: no ${file} in the parser source" >&2
			return 1
		fi
	done
	mkdir -p "$dest" || return 1
	for file in $DEP_PARSER_LICENSE_FILES; do
		cp "${source}/${file}" "${dest}/${file}" || return 1
	done
	return 0
}
