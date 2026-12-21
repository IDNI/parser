#!/bin/bash
# Audit a package prefix (or any tree) for absolute build, staging, store, and
# home paths baked into its artifacts.
#
#   audit-store-paths.sh [--root <folder>]... <path>...
#
# Each <path> is scanned as a whole tree. A store root is audited entry by entry
# by passing the <root>/<dep>/<id>/prefix paths, so a gate can cover the current
# set without failing on immutable superseded entries. Every file that carries
# an absolute home or /tmp path, or a ".staging-" component, is reported with
# the number of distinct paths it holds. Exits 1 when any file carries one.
#
# Each --root names one more folder that no file may hold, in each spelling of
# a Windows tool. A file that holds it is reported as "root<TAB><file>".
#
# Compiler-runtime and system paths (/usr, /lib, ...) are out of scope: they are
# not build, staging, store, or home paths. A mkstemp template such as
# /tmp/foo_XXXXXX is not a baked path and is ignored.
set -u

audit_usage() {
	echo "usage: audit-store-paths.sh [--root <folder>]... <path>..." >&2
	exit 2
}

# Each --root folder as forms. A Windows tool can write a drive folder in any
# case and with any mix of /, \ and the \\ of a C string, so a drive form (fold
# 1) matches all of them, as the drive form and as the Git Bash form.
root_forms=()
root_folds=()
audit_add_root() {
	local root="${1//\\//}" drive rest
	while [ "${root%/}" != "$root" ]; do root="${root%/}"; done
	[ -n "$root" ] || audit_usage
	if [[ $root =~ ^/([A-Za-z])(/.*)?$ ]] || [[ $root =~ ^([A-Za-z]):(/.*)?$ ]]; then
		drive="${BASH_REMATCH[1]}"
		rest="${BASH_REMATCH[2]}"
		root_forms+=("${drive}:${rest}" "/${drive}${rest}")
		root_folds+=(1 1)
	else
		root_forms+=("$root")
		root_folds+=(0)
		if command -v cygpath > /dev/null 2>&1; then
			audit_add_root "$(cygpath -m "$root")"
		fi
	fi
}
while [ "${1:-}" = "--root" ]; do
	[ "$#" -ge 2 ] || audit_usage
	audit_add_root "$2"
	shift 2
done
if [ "$#" -lt 1 ]; then
	audit_usage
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

# Prints the regex of one root form for the grep mode. The third argument
# follows each character: \x00 gives the UTF-16LE spelling of a PE resource
# or a PDB name, so one grep pass finds both spellings.
root_form_regex() {
	local form="$1" fold="$2" z="$3" upper lower c i out=""
	upper="$(printf '%s' "$form" | LC_ALL=C tr a-z A-Z)"
	lower="$(printf '%s' "$form" | LC_ALL=C tr A-Z a-z)"
	for ((i = 0; i < ${#form}; i++)); do
		c="${form:i:1}"
		if [ "$fold" = 1 ] && [ "$c" = / ]; then
			if [ "$grep_mode" = -aoP ]; then
				out+="(?:/${z}|\\\\${z}(?:\\\\${z})?)"
			else
				out+="(/|[\\\\][\\\\]?)"
			fi
		elif [ "$fold" = 1 ] && [ "${upper:i:1}" != "${lower:i:1}" ]; then
			out+="[${upper:i:1}${lower:i:1}]${z}"
		else
			case "$c" in
				[A-Za-z0-9]) out+="${c}${z}" ;;
				*)
					if [ "$grep_mode" = -aoP ]; then
						out+="\\${c}${z}"
					elif [ "$c" = '\' ]; then
						out+='[\\]'
					elif [ "$c" = '^' ]; then
						out+='\^'
					else
						out+="[${c}]"
					fi
					;;
			esac
		fi
	done
	printf '%s' "$out"
}

# The --root folders as one regex. A name character on either side makes
# another folder, so it is no match. The C locale reads a binary file byte by
# byte. An ERE cannot hold a zero byte, so without -P no UTF-16 spelling counts.
root_regex=""
if [ "${#root_forms[@]}" -gt 0 ]; then
	root_wide=""
	for i in "${!root_forms[@]}"; do
		form="$(root_form_regex "${root_forms[$i]}" "${root_folds[$i]}" "")"
		root_regex="${root_regex:+${root_regex}|}${form}"
		if [ "$grep_mode" = -aoP ]; then
			form="$(root_form_regex "${root_forms[$i]}" "${root_folds[$i]}" '\x00')"
			root_wide="${root_wide:+${root_wide}|}${form}"
		fi
	done
	if [ "$grep_mode" = -aoP ]; then
		root_regex="(?<![A-Za-z0-9_.+-])(?:${root_regex})(?![A-Za-z0-9_.+-])"
		root_regex+="|(?<![A-Za-z0-9_.+-]\\x00)(?:${root_wide})(?![A-Za-z0-9_.+-]\\x00)"
	else
		root_regex="(^|[^A-Za-z0-9_.+-])(${root_regex})([^A-Za-z0-9_.+-]|$)"
	fi
fi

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
	if [ -n "$root_regex" ] && [ ! -L "$path" ]; then
		LC_ALL=C grep -rla "-${grep_mode#-ao}" -- "$root_regex" "$path" \
			> "$tmp/root"
		[ "$?" -le 1 ] || exit 2
		while IFS= read -r file; do
			printf 'root\t%s\n' "$file"
		done < "$tmp/root" >> "$tmp/out"
	fi
done

if [ -s "$tmp/out" ]; then
	cat "$tmp/out"
	echo "audit-store-paths: absolute paths found" >&2
	exit 1
fi
echo "audit-store-paths: clean"
