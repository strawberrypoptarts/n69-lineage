#!/usr/bin/env bash
# Our changes on top of the synced source. Runs before the mtimes are set.
set -euo pipefail
: "${SRC:?}" "${GITHUB_WORKSPACE:?}"
here=$GITHUB_WORKSPACE
rm -rf "$SRC/device/apple/n69"
mkdir -p "$SRC/device/apple"
cp -R "$here/device/apple/n69" "$SRC/device/apple/"
while read -r patch; do
  project=$(dirname "${patch#"$here"/patches/}")
  echo "Patching $project: $(basename "$patch")"
  patch -d "$SRC/$project" -p1 --fuzz=0 --no-backup-if-mismatch < "$patch"
done < <(find "$here/patches" -name '*.patch' | sort)
