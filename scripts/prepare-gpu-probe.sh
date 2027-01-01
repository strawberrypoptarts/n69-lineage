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

# Android owns swapchain allocation. Import its linear, DMA-BUF-backed
# native buffers through Mesa's common Android runtime rather than treating
# them as desktop WSI images. Keep the original pNext chain for the import.
p = root / 'src/imagination/vulkan/pvr_image.c'
s = p.read_text()
old = '#include "vk_image.h"'
assert s.count(old) == 1
s = s.replace(old, old + '\n#include "vk_android.h"\n#ifdef VK_USE_PLATFORM_ANDROID_KHR\n#include <hardware/gralloc.h>\n#endif')
old = """   struct pvr_image *image;

   if (wsi_common_is_swapchain_image(pCreateInfo)) {"""
new = """   struct pvr_image *image;

#ifdef VK_USE_PLATFORM_ANDROID_KHR
   const VkImageCreateInfo *android_create_info = pCreateInfo;
   const VkNativeBufferANDROID *anb =
      vk_find_struct_const(pCreateInfo->pNext, NATIVE_BUFFER_ANDROID);
   VkSubresourceLayout android_layouts[4] = {0};
   VkImageDrmFormatModifierExplicitCreateInfoEXT android_modifier = {0};
   VkExternalMemoryImageCreateInfo android_external = {
      .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
      .pNext = &android_modifier,
      .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
   };
   VkImageCreateInfo android_image_info;
   if (anb) {
      if (!anb->handle || anb->handle->numFds < 1)
         return VK_ERROR_INVALID_EXTERNAL_HANDLE;
      VkResult result = vk_android_get_anb_layout(
         pCreateInfo, &android_modifier, android_layouts, ARRAY_SIZE(android_layouts));
      if (result != VK_SUCCESS)
         return result;
      if (android_modifier.drmFormatModifier != DRM_FORMAT_MOD_LINEAR ||
          android_modifier.drmFormatModifierPlaneCount != 1)
         return VK_ERROR_FORMAT_NOT_SUPPORTED;
      android_modifier.pNext = NULL;
      android_image_info = *pCreateInfo;
      android_image_info.pNext = &android_external;
      android_image_info.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
      pCreateInfo = &android_image_info;
   }
   if (!anb)
#endif
   if (wsi_common_is_swapchain_image(pCreateInfo)) {"""
assert s.count(old) == 1
s = s.replace(old, new)
old = """   *pImage = pvr_image_to_handle(image);

   return VK_SUCCESS;
}"""
new = """#ifdef VK_USE_PLATFORM_ANDROID_KHR
   if (anb) {
      result = vk_android_import_anb(&device->vk, android_create_info,
                                     pAllocator, &image->vk);
      if (result != VK_SUCCESS) {
         pvr_image_fini(device, image);
         vk_image_destroy(&device->vk, pAllocator, &image->vk);
         return vk_error(device, result);
      }
   }
#endif

   *pImage = pvr_image_to_handle(image);

   return VK_SUCCESS;
}"""
assert s.count(old) == 1
p.write_text(s.replace(old, new))
p = root / 'src/imagination/vulkan/pvr_physical_device.c'
s = p.read_text()
old = '      .KHR_bind_memory2 = true,'
assert s.count(old) == 1
p.write_text(s.replace(old, '#ifdef VK_USE_PLATFORM_ANDROID_KHR\n'
                           '      .ANDROID_native_buffer = true,\n'
                           '#endif\n' + old))

PY
rm -rf "$mesa/.git"
touch "$SRC/device/apple/n69/.gpu-probe-build"
