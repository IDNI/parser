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
		mkdir -p "$build" && printf '%s' "$prefix" > "$build/install-prefix"
		;;
	--build)
		printf 'build %s\n' "${CCACHE_BASEDIR-<unset>}" \
			>> "${TAU_FAKE_CMAKE_LOG}.ccache"
		;;
	--install)
		prefix="$(cat "$2/install-prefix")" || exit 1
		mkdir -p "$prefix/cmake" && printf 'fake\n' > "$prefix/cmake/fake.txt"
		;;
	*) exec "$TAU_FAKE_CMAKE_REAL" "$@" ;;
esac
