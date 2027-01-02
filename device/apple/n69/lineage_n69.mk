# LineageOS 22.2 (Android 15), Android Go, for the iPhone SE (TSMC A9 S8003, board n69):
# 64-bit, 2 GB of RAM, 1136x640. Bring-up build: software graphics on the DRM display,
# Wi-Fi, Bluetooth, sound, motion sensors and backlight.

DEVICE_PATH := device/apple/n69

# Hardware choices read by device/mainline/common's optional fragments. Set before its
# defaults (options.mk) and product fragments (mainline_common.mk).
TARGET_INITIAL_BRINGUP := true
TARGET_GRAPHICS := swiftshader
TARGET_AUDIO_HAL := hidl-custom
# Read real Linux power_supply data, not Cuttlefish emulator battery values.
TARGET_HEALTH_HAL := default-aidl
TARGET_AUDIO_HAL_TYPE := hidl
TARGET_BLUETOOTH_HAL := none
TARGET_CAMERA_PROVIDER_HAL := none
TARGET_LIGHT_HAL := none
TARGET_SUPPORTS_USB_ACCESSORY_MODE := false
# PWM-vibrator exports FF_RUMBLE; mainline GloDroid discovers it over evdev.
TARGET_HAS_VIBRATOR := true
TARGET_VIBRATOR_HAL := glodroid
include device/mainline/common/optional/options.mk

# ADB asks nothing, as on the iPhone 5 port: ro.adb.secure=0 and persist.sys.usb.config=adb
WITH_ADB_INSECURE := true

# A 64-bit-only build must inherit this *before* core_minimal (via full_base).
# Otherwise core_minimal chooses ro.zygote=zygote32, and odrefresh tries the
# nonexistent dex2oat32 in the arm64-only ART APEX.
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit_only.mk)

# AOSP base and LineageOS' Go mini phone set
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base.mk)
PRODUCT_TYPE := go
$(call inherit-product, vendor/lineage/config/common_mini_go_phone.mk)

# Android Go for this product, then the mainline/common bring-up components: SwiftShader
# Vulkan + ANGLE EGL, minigbm allocator, drmfb composer, health/power/memtrack/keymint/
# gatekeeper, props, sepolicy and the 16 KB page size flags.
PRODUCT_IS_GO := true
$(call inherit-product, device/mainline/common/mainline_common.mk)
# 16 KB page userspace, explicitly: every ELF segment aligned to 16 KB, and bionic without
# a compile-time PAGE_SIZE macro (so libc and Scudo ask the kernel for the page size at runtime).
$(call inherit-product, $(DEVICE_PATH)/device.mk)
PRODUCT_MAX_PAGE_SIZE_SUPPORTED := 16384
PRODUCT_NO_BIONIC_PAGE_SIZE_MACRO := true

PRODUCT_NAME := lineage_n69
PRODUCT_DEVICE := n69
PRODUCT_BRAND := Apple
PRODUCT_MODEL := iPhone SE
PRODUCT_MANUFACTURER := Apple
