#!/usr/bin/env bash
# Compile the G5P Android Vulkan HAL without selecting it in the shipping product.
set -euo pipefail
: "${SRC:?}" "${GITHUB_WORKSPACE:?}"
. "$GITHUB_WORKSPACE/versions.env"
mesa="$SRC/external/mesa"
if [[ -d /build/n69-mesa-host/src/.git && ! -e $mesa ]]; then
  mv /build/n69-mesa-host/src "$mesa"
else
  mkdir -p "$mesa"
  git -C "$mesa" init -q
  git -C "$mesa" fetch --depth 1 "$PVR_MESA_REPO" "$PVR_MESA_COMMIT"
  git -C "$mesa" checkout -q --detach FETCH_HEAD
fi
[[ $(git -C "$mesa" rev-parse HEAD) == "$PVR_MESA_COMMIT" ]]
bash "$GITHUB_WORKSPACE/scripts/patch-mesa-android.sh" "$mesa"
rm -rf "$mesa/.git"
touch "$SRC/device/apple/n69/.gpu-probe-build"
