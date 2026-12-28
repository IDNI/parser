#!/bin/bash
# The cmake of a producer in the self-checks: a configure writes its arguments
# to TAU_FAKE_CMAKE_LOG, and a build or an install compiles nothing. Each
# other call goes to the cmake in TAU_FAKE_CMAKE_REAL.

set -u
case "${1:-}" in
	-S)
		# A configure and a build log the ccache base folder of their caller.
		printf 'configure %s\n' "${CCACHE_BASEDIR-<unset>}" \
			>> "${TAU_FAKE_CMAKE_LOG}.ccache"
		build="" prefix="" next=""
		for arg in "$@"; do
			printf '%s\n' "$arg" >> "$TAU_FAKE_CMAKE_LOG"
			[ "$next" = "-B" ] && build="$arg"
			next="$arg"
			case "$arg" in
				-DCMAKE_INSTALL_PREFIX=*) prefix="${arg#*=}" ;;
			esac
		done
		mkdir -p "$build" && printf '%s' "$prefix" > "$build/install-prefix" \
			&& printf '%s' "$2" > "$build/source"
		;;
	--build)
		printf 'build %s\n' "${CCACHE_BASEDIR-<unset>}" \
			>> "${TAU_FAKE_CMAKE_LOG}.ccache"
		;;
	--install)
		prefix="$(cat "$2/install-prefix")" || exit 1
		mkdir -p "$prefix/cmake" && printf 'fake\n' > "$prefix/cmake/fake.txt" \
			|| exit 1
		# A check of the package audit: the source folder in a binary file, as
		# a linker can put it there.
		if [ "${TAU_FAKE_CMAKE_LEAK_SOURCE:-}" = 1 ]; then
			mkdir -p "$prefix/bin" && printf 'fake\0%s/src/x.h\0' \
				"$(cat "$2/source")" > "$prefix/bin/fake.bin" || exit 1
		fi
		;;
	*) exec "$TAU_FAKE_CMAKE_REAL" "$@" ;;
esac
