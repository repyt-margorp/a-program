#!/usr/bin/env bash
set -euo pipefail

prototype=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repository=$(cd -- "$prototype/../../.." && pwd)
build=${1:-"$repository/build/prototype/retained-demands"}
mkdir -p -- "$build"
stage=$(mktemp -d -- "$build/compiler.XXXXXX")
stage=$(cd -- "$stage" && pwd)

mkdir -p -- "$stage/src/prototype"
cp -a -- "$repository/src/compiler" "$repository/src/Makefile" "$stage/src/"
cp -a -- "$repository/src/prototype/constructor_index_refinement" \
	"$repository/src/prototype/descriptor_subject" "$stage/src/prototype/"
cp -a -- "$repository/examples" "$stage/"

for name in verify-claim-reuse reuse-term-index reuse-spine-owner save-checkpoints retain-demands; do
	patch --batch --forward --fuzz=0 -d "$stage" -p1 < "$prototype/$name.patch" >&2
done

printf '%s\n' "$stage"
