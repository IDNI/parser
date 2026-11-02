#!/bin/bash
# Audit a package prefix (or any tree) for absolute build, staging, store, and
# home paths baked into its artifacts.
#
#   audit-store-paths.sh <path>...
#
# Each <path> is scanned as a whole tree. A store root is audited entry by entry
# by passing the <root>/<dep>/<id>/prefix paths, so a gate can cover the current
# set without failing on immutable superseded entries. Every file that carries
# an absolute home or /tmp path, or a ".staging-" component, is reported with
# the number of distinct paths it holds. Exits 1 when any file carries one.
#
# Compiler-runtime and system paths (/usr, /lib, ...) are out of scope: they are
# not build, staging, store, or home paths. A mkstemp template such as
# /tmp/foo_XXXXXX is not a baked path and is ignored.
set -u

if [ "$#" -lt 1 ]; then
	echo "usage: audit-store-paths.sh <path>..." >&2
	exit 2
fi

# A baked path is a build, staging, store, or home path. Any home counts, not
# just the current user's: a path under another account, a vendored tarball, or
# a macOS runner still leaks the build environment. The name component and the
# trailing slash stop a mkstemp template such as /tmp/foo_XXXXXX from matching.
# The path must not be preceded by a path or word character: that is what keeps
# a Boost Spirit qi header path, whose middle component is the word home, from
# reading as a home path under another account.
# Git Bash and MSVC spell the home directory as /c/Users/<user>,
# C:/Users/<user>, or C:\Users\<user>; all three are home paths.
# Emscripten bakes its virtual home, /home/web_user, into every JS file that
# carries its file system; it is not a build path, so it and anything below it
# are exempt, while every other home still counts.
# Two Boost comments name an example path: framework.ipp writes
# /tmp/mylogsink.xml and parameter_cache.hpp writes /home/user/.boost_compute.
# Neither is a build path, so the exact literals are exempt too.
if echo x | grep -qP 'x' 2>/dev/null; then
	grep_mode=-aoP
	pattern='(?<![A-Za-z0-9_/\\])(/home/(?!web_user(?:$|[^A-Za-z0-9_.+-]))[A-Za-z0-9_.+-]+|/Users/[A-Za-z0-9_.+-]+|/[A-Za-z]/Users/[A-Za-z0-9_.+-]+|/root|/tmp/[A-Za-z0-9_.+-]+|[A-Za-z]:[\\/]Users[\\/][A-Za-z0-9_.+-]+)[\\/A-Za-z0-9_.+-]*'
	exclude='XXXXXX$|^/tmp/mylogsink\.xml$|^/home/user/\.boost_compute/'
	strip=''
else
	grep_mode=-aoE
	pattern='(^|[^A-Za-z0-9_/\\])(/home/[A-Za-z0-9_.+-]+|/Users/[A-Za-z0-9_.+-]+|/[A-Za-z]/Users/[A-Za-z0-9_.+-]+|/root|/tmp/[A-Za-z0-9_.+-]+|[A-Za-z]:[\\/]Users[\\/][A-Za-z0-9_.+-]+)[\\/A-Za-z0-9_.+-]*'
	exclude='XXXXXX$|^/home/web_user(/|$)|^/tmp/mylogsink\.xml$|^/home/user/\.boost_compute/'
	strip='^[^/A-Za-z]'
fi
staging='\.staging-[A-Za-z0-9_-]+'
regex="${pattern}|${staging}"

# One grep pass per tree, not one process per file: a store package holds
# thousands of files, and a process per file dominates the audit on Windows.
tmp="$(mktemp -d)" || exit 1
trap 'rm -rf "$tmp"' EXIT INT TERM

audit_emit_match() {
	local root="$1" file="$2" line="$3"
	local path text
	if [ -n "$file" ]; then
		path="$file"
		text="$line"
	else
		path="${line%%:*}"
		[ "$path" = "$line" ] && return 0
		text="${line#*:}"
	fi
	if [ -n "$strip" ]; then
		case "$text" in
			[!/A-Za-z]*) text="${text#?}" ;;
		esac
	fi
	[[ $text =~ $exclude ]] && return 0
	case "$path" in
		./*) path="${path#./}" ;;
	esac
	printf '%s/%s\t%s\n' "$root" "$path" "$text"
}

# The sorted stream groups each path, so counting a group and printing its
# first three matches reproduces the per-file sort -u | head -3.
audit_print_grouped() {
	local line next_path match path count shown
	path=""
	count=0
	shown=0
	while IFS= read -r line; do
		next_path="${line%%$'\t'*}"
		[ "$next_path" = "$line" ] && continue
		match="${line#*$'\t'}"
		if [ "$next_path" != "$path" ]; then
			if [ "$count" -gt 0 ]; then
				printf '%d\t%s\n' "$count" "$path"
			fi
			path="$next_path"
			count=0
			shown=0
		fi
		count=$((count + 1))
		if [ "$shown" -lt 3 ]; then
			echo "    $match" >&2
			shown=$((shown + 1))
		fi
	done
	if [ "$count" -gt 0 ]; then
		printf '%d\t%s\n' "$count" "$path"
	fi
}

scan_tree() {
	local root="$1" prefix
	# find does not follow a symlink start point, so neither does the audit.
	[ -L "$root" ] && return 0
	prefix="${root%/}"
	while [ "$prefix" != "${prefix%/}" ]; do prefix="${prefix%/}"; done
	(
		cd "$root" || exit 1
		: > "$tmp/plain"
		: > "$tmp/colon"
		# Hold the two list files open: a reopen per file is slow on Git Bash.
		exec 8>> "$tmp/plain"
		exec 9>> "$tmp/colon"
		find . -type f -print0 2>/dev/null \
			| while IFS= read -r -d '' f; do
				case "$f" in
					*:*) printf '%s\0' "$f" >&9 ;;
					*)   printf '%s\0' "$f" >&8 ;;
				esac
			done
		exec 8>&- 9>&-
		{
			if [ -s "$tmp/plain" ]; then
				xargs -0 grep -H "${grep_mode}" -- "$regex" \
					< "$tmp/plain" 2>/dev/null \
					| while IFS= read -r line; do
						audit_emit_match "$prefix" "" "$line"
					done
			fi
			# A colon in the file name breaks the "path:match" split, so
			# grep those one file at a time without -H.
			if [ -s "$tmp/colon" ]; then
				while IFS= read -r -d '' f; do
					grep "${grep_mode}" -- "$regex" "$f" 2>/dev/null \
						| while IFS= read -r line; do
							audit_emit_match "$prefix" "$f" "$line"
						done
				done < "$tmp/colon"
			fi
		} | sort -u -t $'\t' -k1,1 -k2,2 \
			| audit_print_grouped
	)
}

: > "$tmp/out"
for path in "$@"; do
	if [ ! -d "$path" ]; then
		echo "audit-store-paths: not a directory: '${path}'" >&2
		exit 2
	fi
	scan_tree "$path" >> "$tmp/out"
done

if [ -s "$tmp/out" ]; then
	cat "$tmp/out"
	echo "audit-store-paths: absolute paths found" >&2
	exit 1
fi
echo "audit-store-paths: clean"
