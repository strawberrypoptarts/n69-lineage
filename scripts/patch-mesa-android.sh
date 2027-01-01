#!/usr/bin/env bash
# Shared Android port patches for standalone NDK and full Android builds.
set -euo pipefail
: "${GITHUB_WORKSPACE:?}"
mesa="${1:?Mesa source directory}"
git -C "$mesa" apply --check "$GITHUB_WORKSPACE/mesa/patches/0001-pvr-android-ahb.patch"
git -C "$mesa" apply "$GITHUB_WORKSPACE/mesa/patches/0001-pvr-android-ahb.patch"
git -C "$mesa" apply --check "$GITHUB_WORKSPACE/mesa/patches/0002-pvr-android-imported-cpu-mapping.patch"
git -C "$mesa" apply "$GITHUB_WORKSPACE/mesa/patches/0002-pvr-android-imported-cpu-mapping.patch"
git -C "$mesa" apply --check "$GITHUB_WORKSPACE/mesa/patches/0003-pvr-g5p-final-stencil-limits.patch"
git -C "$mesa" apply "$GITHUB_WORKSPACE/mesa/patches/0003-pvr-g5p-final-stencil-limits.patch"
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
s = s.replace(old, '-Dgbm=disabled')
# Compile every independent object even after one fails, so a single run
# reveals all presently reachable Android compatibility errors.
old = 'ninja -C $(MESON_OUT_DIR)/build'
assert s.count(old) == 1
p.write_text(s.replace(old, 'ninja -k 0 -C $(MESON_OUT_DIR)/build'))
# Android is Linux but uses Bionic, not musl. The Orchard musl-specific
# default-thread-stack workaround calls an API that Bionic does not have.
p = root / 'src/util/u_thread.c'
s = p.read_text()
old = '#if DETECT_OS_LINUX && !defined(__GLIBC__)'
assert s.count(old) == 1
p.write_text(s.replace(old, '#if DETECT_OS_LINUX && !DETECT_OS_ANDROID && !defined(__GLIBC__)'))
# Clang rejects const-discarding pointer conversions in two Orchard GPU
# paths. Preserve read-only NIR access and use a correctly typed callback
# context, rather than suppressing the compiler diagnostics.
p = root / 'src/imagination/g5p/g5p_texel_backend.h'
s = p.read_text()
old = '   nir_deref_instr *d = nir_get_tex_deref(t, nir_tex_src_texture_deref);'
assert s.count(old) == 1
p.write_text(s.replace(old, '''   const int idx = nir_tex_instr_src_index(t, nir_tex_src_texture_deref);
   const nir_deref_instr *d = idx < 0 ? NULL : nir_src_as_deref(t->src[idx].src);'''))
p = root / 'src/imagination/vulkan/pvr_arch_g9p_gfx.c'
s = p.read_text()
old = '            const unsigned zero = 0;'
assert s.count(old) == 1
p.write_text(s.replace(old, '            unsigned zero = 0;'))
p = root / 'src/imagination/vulkan/pvr_wsi.c'
s = p.read_text()
old = '   /* The Apple PowerVR devices (A7 to A10)'
start = s.index(old)
end = s.index('   pdevice->vk.wsi_device', start)
# The Orchard fork's Wayland swapchain sizing is not part of Android WSI.
p.write_text(s[:start] + '#ifdef VK_USE_PLATFORM_WAYLAND_KHR\n' + s[start:end] +
             '#endif\n' + s[end:])

PY
