#!/bin/bash
# Self-check: regenerate every committed parser from its own grammar with
# the just-built tgf tool and fail if the output differs from what's committed.
set -euo pipefail
# set -e ends the script with no text.
trap 'echo "roundtrip: FAIL at line $LINENO: exit code $? of: $BASH_COMMAND" >&2' ERR
TOP="$(cd "$(dirname "$0")/.." && pwd)"
TGF="${1:-$TOP/build/release/tgf}"
# Resolve tgf from the root, so each run folder of an entry gets the same
# tool. On Windows, cygpath knows the drive, UNC and drive-relative forms.
case "$TGF" in */*|*\\*|*:*)
	CYGPATH="$(type -P cygpath || true)"
	if [ -n "$CYGPATH" ]; then
		case "$CYGPATH" in /*) ;; *) CYGPATH="$PWD/$CYGPATH" ;; esac
		TGF="$(cd "$TOP" && "$CYGPATH" -au -- "$TGF")"
	fi ;;
esac
case "$TGF" in */*) ;; *) TGF="$(cd "$TOP" && type -P -- "$TGF")" || { echo "roundtrip: $1 not found in PATH" >&2; exit 1; } ;; esac
case "$TGF" in /*) ;; *) TGF="$TOP/$TGF" ;; esac

# grammar|output_dir|name|utf8(0/1)[|header_only(0/1)|run_dir]
# tgf runs in run_dir (default: the root), and the grammar path is relative
# to it, because the header names the grammar by that path.
ENTRIES=(
	"src/format/tgf/tgf.tgf|src/format/tgf|tgf_parser|1"
	"src/format/json/json.tgf|src/format/json|json_parser|1"
	"src/format/iri/iri.tgf|src/format/iri|iri_parser|1"
	"src/format/xml/xml.tgf|src/format/xml|xml_parser|1"
	"src/tgf/tgf_repl.tgf|src/tgf|tgf_repl_parser|1"
	"src/format/treemr/treemr.tgf|src/format/treemr|treemr_parser|1"
	"src/format/tgf.test/tgf.test.tgf|src/format/tgf.test|tgf_test_parser|1"
	"examples/csv_parser10/csv.tgf|examples/csv_parser10|csv_parser|1|1"
	"xid.tgf|tests/fixtures|xid_test_parser|1|1|tests/fixtures"
)

# Without a template, mktemp of macOS does not read TMPDIR.
TMP="$(mktemp -d "${TMPDIR:-/tmp}/tgf-roundtrip.XXXXXX")"
trap "rm -rf '$TMP'" EXIT

checked=0
skipped=0

for entry in "${ENTRIES[@]}"; do
	IFS='|' read -r grammar outdir name utf8 header_only rundir <<< "$entry"
	header_only="${header_only:-0}"
	rundir="${rundir:-.}"
	exts=(h cpp)
	[ "$header_only" = "1" ] && exts=(h)

	missing=0
	[ -f "$TOP/$rundir/$grammar" ] || missing=1
	for ext in "${exts[@]}"; do
		[ -f "$TOP/$outdir/$name.generated.$ext" ] || missing=1
	done
	if [ "$missing" = "1" ]; then
		echo "roundtrip: skip $name (grammar or committed output missing)"
		skipped=$((skipped + 1))
		continue
	fi

	gendir="$TMP/$name"
	mkdir -p "$gendir"
	args=("$grammar" gen --name "$name" --output-dir "$gendir")
	if [ "$header_only" = "1" ]; then
		args+=(--header-only true)
	else
		args+=(--header-only false)
	fi
	[ "$utf8" = "1" ] && args+=(--utf8)

	rc=0
	( cd "$TOP/$rundir" && "$TGF" "${args[@]}" ) >"$TMP/$name.log" 2>&1 || rc=$?
	if [ "$rc" -ne 0 ]; then
		echo "roundtrip: FAIL $name: exit code $rc of the generator"
		cat "$TMP/$name.log"
		exit 1
	fi

	for ext in "${exts[@]}"; do
		gen_file="$gendir/$name.generated.$ext"
		committed_file="$TOP/$outdir/$name.generated.$ext"
		# A Windows checkout or a Windows tgf can end lines with CR LF.
		if ! cmp -s <(tr -d '\r' < "$committed_file") <(tr -d '\r' < "$gen_file"); then
			echo "roundtrip: FAIL $name.generated.$ext differs from committed output"
			diff -u <(tr -d '\r' < "$committed_file") <(tr -d '\r' < "$gen_file") | head -40
			exit 1
		fi
	done

	checked=$((checked + 1))
done

echo "roundtrip: checked $checked, skipped $skipped"
