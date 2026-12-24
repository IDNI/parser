#!/bin/bash
# A dependency producer for the self-checks. A copy at scripts/dep/<target>/
# <dep>.sh prints the prefix of the fake package that the self-check makes.
# It starts no process, because a process start is slow on Windows.

set -u
root="${BASH_SOURCE[0]%/scripts/dep/*}"
dep="${BASH_SOURCE[0]##*/}"
dep="${dep%.sh}"
prefix="${root}/fake-packages/${dep}/fake-${dep}/prefix"
if [ ! -f "${prefix}/include/${dep}.h" ]; then
	echo "dep-${dep}: no fake package at ${prefix}" >&2
	exit 1
fi
echo "dep-${dep}: package prefix: ${prefix}"
