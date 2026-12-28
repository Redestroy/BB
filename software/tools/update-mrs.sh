#!/bin/sh
# Pins BB to another MRS commit: rewrites cmake/mrs-files.txt from a local MRS checkout.
#   tools/update-mrs.sh <path to an MRS checkout> <commit>
set -eu
[ $# -eq 2 ] || { sed -n '2,3p' "$0"; exit 2; }
out="$(cd "$(dirname "$0")/.." && pwd)/cmake/mrs-files.txt"
commit=$(git -C "$1" rev-parse --verify "$2^{commit}")
root=MRSlib/libmrs
{
	echo "commit $commit"
	git -C "$1" ls-tree -r --name-only "$commit" -- $root/core $root/algorithms $root/tests/third_party/doctest.h |
		while read -r file; do
			echo "$(git -C "$1" cat-file blob "$commit:$file" | sha256sum | cut -d' ' -f1) ${file#$root/}"
		done
} > "$out.new"
mv "$out.new" "$out"
echo "$out: $(($(wc -l < "$out") - 1)) files at $commit"
