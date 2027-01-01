# n69 audit: boot and bring-up

This is a static review plus evidence from the previously installed Android images
and serial boot logs, not a successful hardware boot test.

## Confirmed and addressed

- Previous images entered Android userspace but selected zygote32 on an arm64-only
  system, where dex2oat32 was missing. The main boot-fix commit selects the
  arm64-only Android product configuration.
- The ADBE DRM driver was not represented in Minigbm's driver registry, so its
  allocator could not initialize. The main boot-fix commit registers the generic
  dumb-buffer backend for the pinned driver's actual DRM name, adbe.
- The AOP gyroscope fallback scale was 1,000 times too large. The pinned IIO
  drivers export type-shared scale attributes. Read those attributes first, and
  use the corrected gyro constant when they are missing.
- The sensor HAL now checks sampling-frequency and stop failures, wakes polling
  on state changes, avoids overflow in the sample-rate calculation, and provides
  the legacy setDelay callback.
- First stage now refuses to guess which partition to mount and requires the
  bootloader's explicit root argument; the QEMU test already supplies one.
- Image verification now runs read-only ext4 checks and checks load-segment
  file-offset/virtual-address congruence for the 16 KiB kernel.
- Installer image reconstruction accepts images larger than 4 GiB, and packing
  fails on an unexpected EOF instead of looping forever.
- CI attempts to preserve compiled state even after image collection or
  publication failure. The installer dispatch is nonfatal so a failed dispatch
  does not prevent the completed build from saving reusable state.

## Remaining validation

- Boot the newly built images on actual n69 hardware and capture serial logs.
  The prior boot reached zygote and system_server; graphics and ART remain the
  priority. ART's existing non-4 KiB boot-image behavior needs investigation if
  startup remains blocked; its safety checks have not been bypassed.
- Confirm display, touch, sensor axes/rates, audio, suspend/resume and radio
  behavior on hardware. Kernel firmware-loading messages alone do not prove
  working Wi-Fi or Bluetooth. The old system and vendor ext4 images checked
  clean.
- The port is experimental, not appropriate as a daily driver. Restore
  enforcing SELinux and authenticated debugging before regular use.
- Review installation recovery across power interruption; the sequence of file
  replacements is not a fully transactional update. Keep a separate backup.
- Rebuild the initramfs as well as the Android images to incorporate every
  change on this audit branch. Do not change the ref of an in-flight relay
  build.
