# iPhone SE (TSMC S8003, n69) on LineageOS 22.2 (Android 15, Go), bring-up build.
# Bring-up graphics (SwiftShader + ANGLE, minigbm, drmfb composer), health, power,
# keymint, gatekeeper, memtrack, audio policy base, Wi-Fi supplicant and properties
# come from device/mainline/common (inherited in lineage_n69.mk).

# First goal: LineageOS's home screen on the panel, with touch and adb.
PRODUCT_SHIPPING_API_LEVEL := 33
PRODUCT_OTA_ENFORCE_VINTF_KERNEL_REQUIREMENTS := false
PRODUCT_CHARACTERISTICS := default
PRODUCT_AAPT_CONFIG := normal
PRODUCT_AAPT_PREF_CONFIG := xhdpi

$(call inherit-product, $(SRC_TARGET_DIR)/product/emulated_storage.mk)

# Android Go requests RGB565 task snapshots, which A9 PowerVR cannot render.
# The n69 product uses the already verified RGBA8888 graphics path instead.
PRODUCT_PACKAGE_OVERLAYS += device/apple/n69/overlay

# Mainline Linux has no ashmem
PRODUCT_SYSTEM_PROPERTIES += sys.use_memfd=true
# SwiftShader supports RGBA8888 render targets; drmfb converts to ADBE's XRGB8888.
PRODUCT_SYSTEM_PROPERTIES += ro.surface_flinger.default_composition_pixel_format=1

# The panel is 1136x640 at 2x (326 ppi). Two cores and software rendering: give services
# and apps more time before Android counts them as hung.
PRODUCT_VENDOR_PROPERTIES += \
    ro.sf.lcd_density=320 \
    vendor.hwc.drm.device=adbe \
    ro.hw_timeout_multiplier=3 \
    wifi.interface=wlan0 \
    persist.vendor.n69.allow_suspend=0

# Time for a frame, as on the iPhone 5 port
PRODUCT_VENDOR_PROPERTIES += \
    debug.sf.use_phase_offsets_as_durations=1 \
    debug.sf.late.sf.duration=20000000 \
    debug.sf.late.app.duration=20000000 \
    debug.sf.early.sf.duration=20000000 \
    debug.sf.early.app.duration=20000000 \
    debug.sf.earlyGl.sf.duration=20000000 \
    debug.sf.earlyGl.app.duration=20000000

# Files
PRODUCT_COPY_FILES += \
    device/apple/n69/etc/init.n69.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/hw/init.n69.rc \
    device/apple/n69/etc/fstab.n69:$(TARGET_COPY_OUT_VENDOR)/etc/fstab.n69 \
    device/apple/n69/etc/ueventd.rc:$(TARGET_COPY_OUT_VENDOR)/etc/ueventd.n69.rc \
    device/apple/n69/etc/firmware-goes-here:$(TARGET_COPY_OUT_VENDOR)/firmware/README \
    frameworks/native/data/etc/android.hardware.touchscreen.multitouch.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.touchscreen.multitouch.xml

# Audio: loudspeaker (CS35L19 on card "iPhone Speaker"), HIDL audio 7.1 + legacy primary HAL
PRODUCT_PACKAGES += \
    android.hardware.audio.service \
    android.hardware.audio@7.1-impl \
    android.hardware.audio.effect@7.0-impl \
    audio.primary.n69

PRODUCT_COPY_FILES += \
    device/apple/n69/audio/primary_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/primary_audio_policy_configuration.xml \
    frameworks/av/media/libeffects/data/audio_effects.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_effects.xml

# Bluetooth: HIDL 1.1 HCI service on the kernel's hci0 (hci_bcm owns the chip)
PRODUCT_PACKAGES += \
    android.hardware.bluetooth@1.1-service.n69

PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.bluetooth.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth.xml \
    frameworks/native/data/etc/android.hardware.bluetooth_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth_le.xml

# Experimental A9 camera bridge: the pinned ISP outputs NV12, handled by
# our external camera provider patch. Front/back metadata is not yet implemented.
PRODUCT_PACKAGES += android.hardware.camera.provider-V1-external-service
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.camera.external.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.external.xml

# Real Linux thermal sensors/cooling state; kernel handles safety.
PRODUCT_PACKAGES += android.hardware.thermal-service.n69

# Light: the DWI backlight controller (apple-dwi-bl), AIDL light HAL
PRODUCT_PACKAGES += \
    android.hardware.light-service.n69

# Motion sensors: AOP accelerometer and gyroscope through Linux's IIO (sensors/)
PRODUCT_PACKAGES += \
    android.hardware.sensors@1.0-impl \
    android.hardware.sensors@1.0-service \
    sensors.n69

PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.sensor.accelerometer.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.accelerometer.xml \
    frameworks/native/data/etc/android.hardware.sensor.gyroscope.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.gyroscope.xml

# Wi-Fi: BCM43452 with brcmfmac; AIDL IWifi/default service using the legacy vendor HAL
# in wifi/ (libwifi-hal-n69) and wpa_supplicant (NL80211)
PRODUCT_PACKAGES += \
    android.hardware.wifi-service

PRODUCT_COPY_FILES += \
    external/wpa_supplicant_8/wpa_supplicant/wpa_supplicant_template.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant.conf \
    device/apple/n69/wifi/wpa_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant_overlay.conf \
    frameworks/native/data/etc/android.hardware.wifi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.xml

# USB debugging asks nothing on this bring-up build (WITH_ADB_INSECURE in lineage_n69.mk)
