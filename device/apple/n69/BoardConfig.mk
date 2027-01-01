# BoardConfig for the iPhone SE (2016), TSMC A9 (S8003), board n69 (iPhone8,4)
# 64-bit Twister cores, 2 GB RAM, 1136x640 panel, PowerVR GT7600, NVMe storage.

DEVICE_PATH := device/apple/n69

# 16 KB pages: the A9 kernel (Orchard apple-16k) runs with CONFIG_ARM64_16K_PAGES
TARGET_BOOTS_16K := true

# Common bring-up helpers from device/mainline/common: 16 KB userspace, sepolicy,
# Wi-Fi supplicant setup, properties. Graphics/composer/HAL choices are made in
# lineage_n69.mk through its optional/* fragments.
include device/mainline/common/BoardConfigMainlineCommon.mk

# Allocator: Android Go makes mainline/common's BoardConfig set MALLOC_SVELTE := true, which
# switches libc from Scudo to jemalloc. Android 15's jemalloc refuses a 16 KB page kernel
# ("<jemalloc>: Unsupported system page size"), so Android init dies before the framework
# starts. Keep Scudo (16 KB ELF alignment, page size at runtime); these must come after the
# include, since makefiles evaluate top to bottom.
MALLOC_SVELTE := false
MALLOC_LOW_MEMORY := false

# Arch: Apple Twister (ARMv8.0-A). Android 15's Soong has no cortex-a57 variant;
# cortex-a53 (ARMv8.0-A, no LSE) asks for nothing Twister lacks.
# 64-bit only: Android 15 on a 16 KB page kernel, no 32-bit compat apps.
TARGET_ARCH := arm64
TARGET_ARCH_VARIANT := armv8-a
TARGET_CPU_VARIANT := cortex-a53
TARGET_CPU_ABI := arm64-v8a
TARGET_CPU_ABI2 :=
TARGET_SUPPORTS_64_BIT_APPS := true
TARGET_SUPPORTS_32_BIT_APPS := false

TARGET_BOARD_PLATFORM := s8003
TARGET_BOOTLOADER_BOARD_NAME := n69
TARGET_NO_BOOTLOADER := true
# m1n1 starts our own kernel and the first stage (kernel/, initramfs/)
TARGET_NO_KERNEL := true
TARGET_NO_RECOVERY := true

# system.img and vendor.img are ext4 files kept on the Linux partition (/android),
# mounted as loop devices by initramfs/init.c. No dynamic partitions, no super.
TARGET_USERIMAGES_USE_EXT4 := true
BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_SYSTEMIMAGE_PARTITION_SIZE := 2684354560
BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_VENDORIMAGE_PARTITION_SIZE := 536870912
TARGET_COPY_OUT_VENDOR := vendor
BOARD_FLASH_BLOCK_SIZE := 4096

# A real vendor image with a VNDK version: libcutils only uses memfd when
# ro.vndk.version is set, and mainline has no ashmem to fall back on.
BOARD_VNDK_VERSION := current
DEVICE_MANIFEST_FILE := $(DEVICE_PATH)/manifest.xml
DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE := $(DEVICE_PATH)/framework_matrix.xml
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy

# Wi-Fi: BCM43452 ("hans") with mainline's brcmfmac, nl80211 wpa_supplicant.
# The legacy vendor HAL (wifi/) is picked up through libwifi-hal by the patch to
# frameworks/opt/net/wifi/libwifi_hal (BOARD_WLAN_DEVICE n69).
BOARD_WLAN_DEVICE := n69
BOARD_HOSTAPD_DRIVER := NL80211
BOARD_WPA_SUPPLICANT_DRIVER := NL80211
WPA_SUPPLICANT_VERSION := VER_0_8_X
BOARD_WPA_SUPPLICANT_PRIVATE_LIB := lib_driver_cmd_n69
BOARD_HOSTAPD_PRIVATE_LIB := lib_driver_cmd_n69
# No hotspot yet
WIFI_HIDL_FEATURE_DISABLE_AP := true

# Only the dedicated GPU compile probe creates this marker. Keep ANGLE and
# SwiftShader as the product's default until the Android Vulkan HAL is tested.
ifneq ($(wildcard $(DEVICE_PATH)/.gpu-probe-build),)
BOARD_MESA3D_USES_MESON_BUILD := true
BOARD_MESA3D_VULKAN_DRIVERS := imagination
BOARD_MESA3D_GALLIUM_DRIVERS :=
BOARD_MESA3D_BUILD_LIBGBM := false
BOARD_MESA3D_MESON_ARGS := -Dmesa-clc=system -Dprecomp-compiler=system -Dvideo-codecs= -Dbuild-tests=false
endif
