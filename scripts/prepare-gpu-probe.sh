#!/usr/bin/env bash
# Compile the G5P Android Vulkan HAL without selecting it in the shipping product.
set -euo pipefail
: "${SRC:?}" "${GITHUB_WORKSPACE:?}"
. "$GITHUB_WORKSPACE/versions.env"
mesa="$SRC/external/mesa"
mkdir -p "$mesa"
git -C "$mesa" init -q
git -C "$mesa" fetch --depth 1 "$PVR_MESA_REPO" "$PVR_MESA_COMMIT"
git -C "$mesa" checkout -q --detach FETCH_HEAD
[[ $(git -C "$mesa" rev-parse HEAD) == "$PVR_MESA_COMMIT" ]]
python3 - "$mesa" <<'PY'
from pathlib import Path
import sys
root = Path(sys.argv[1])
p = root / 'android/Android.mk'
s = p.read_text()
old = 'MESA_VK_LIB_SUFFIX_swrast := lvp'
assert s.count(old) == 1
p.write_text(s.replace(old, old + '\nMESA_VK_LIB_SUFFIX_imagination := powervr_mesa'))
p = root / 'android/mesa3d_cross.mk'
s = p.read_text()
old = 'PATH=/usr/bin:/usr/local/bin:$$PATH meson'
assert s.count(old) == 1
s = s.replace(old, 'PATH=/tmp/n69-mesa-tools/bin:/usr/bin:/usr/local/bin:$$PATH meson')
# Android Vulkan-only build needs no desktop GBM or EGL binaries.
old = '-Dgbm=enabled'
assert s.count(old) == 1
p.write_text(s.replace(old, '-Dgbm=disabled'))
p = root / 'src/imagination/vulkan/pvr_wsi.c'
s = p.read_text()
old = '   /* The Apple PowerVR devices (A7 to A10)'
start = s.index(old)
end = s.index('   pdevice->vk.wsi_device', start)
# The Orchard fork's Wayland swapchain sizing is not part of Android WSI.
p.write_text(s[:start] + '#ifdef VK_USE_PLATFORM_WAYLAND_KHR\n' + s[start:end] +
             '#endif\n' + s[end:])
PY
rm -rf "$mesa/.git"
touch "$SRC/device/apple/n69/.gpu-probe-build"
