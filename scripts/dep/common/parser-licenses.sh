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

# dep_parser_check_notice <tag> <notice> <prefix> <name>
# Each other library in <prefix>/share/licenses needs a part in <notice>: a
# line of 100 or more dashes, then a line that starts with "<library>:".
dep_parser_check_notice() {
	local tag="$1" notice="$2" prefix="$3" name="$4" dir lib missing=0
	for dir in "${prefix}/share/licenses"/*/; do
		[ -d "$dir" ] || continue
		lib="$(basename "$dir")"
		[ "$lib" = "$name" ] && continue
		if ! awk -v lib="$lib" '
			{ sub(/\r$/, "") }
			after_rule && index($0, lib ":") == 1 { found = 1; exit }
			{ after_rule = ($0 ~ /^-+$/ && length($0) >= 100) }
			END { exit !found }' "$notice"; then
			echo "${tag}: ${notice} has no part for ${lib}" >&2
			missing=1
		fi
	done
	return "$missing"
}
