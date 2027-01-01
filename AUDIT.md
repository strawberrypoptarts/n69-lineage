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

## On-device follow-up: first completed Android boot

ADB confirmed `sys.boot_completed=1`. Power and backlight respond, but SystemUI
and Launcher3 repeatedly abort with "Failed to importBuffer. Driver is
uninitialized." The only DRM node is card0 (0660 system:graphics); these apps
have neither access to that node nor a render node.

This change makes ADBE expose a render node and keeps modesetting on the primary
node. Minigbm's privileged allocator allocates dumb buffers via card0; app-side
mappers can import PRIME buffers and map their DMA-BUF file descriptors via the
render node, using GEM_CLOSE instead of render-forbidden dumb destroy.

The observed SurfaceFlinger target was RGBA8888, while the pinned ADBE primary
plane accepts XRGB8888 and drmfb translates ABGR8888 to XBGR8888. Configure the
physical client target as BGRA8888, which can be scanned out as XRGB8888, and
make drmfb accept it. The importer also excludes the optional metadata fd from
the list of image planes.

These changes are based on on-device logs and exact pinned sources; they have
not yet been compiled or hardware-tested. The kernel must be rebuilt for the
new render minor, followed by incremental Android compilation.

## On-device follow-up: render node works, BGRA target does not

The rebuilt kernel exposed renderD128 with the expected permissions. ADB
logcat then showed SurfaceFlinger aborting in RenderEngine:
"Failed to create a valid texture ... format:5". SwiftShader cannot render
to the requested BGRA target. Revert the SurfaceFlinger target to RGBA8888.

For ADBE only, drmfb now uses two separately allocated XRGB8888 dumb
scanout buffers and converts the linear client target into the inactive
buffer after waiting for the prior page flip. It validates the input
dimensions, stride, offsets and DMA-BUF size and synchronizes CPU access.
The normal importer remains in use on other DRM drivers. The exact
channel conversion loop passed a native test with padded rows and both
channel orders. The compositor still needs Android compilation and
hardware testing. This change does not require another kernel build.

## On-device follow-up: Android boots, but CRTC is disabled

With the RGBA-to-XRGB build, ADB reports sys.boot_completed=1, zygote running,
and stable SurfaceFlinger and system_server processes. SystemUI and Launcher3
start, but card0-eDP-1/enabled remains disabled. The composer logs
"Failed to enable CRTC 37 for display 39 (eDP-1): Permission denied".
The repeated drmWaitBlank EINVAL is consistent with that inactive CRTC.

The ADBE allocator opens the primary node before the composer. An initial
primary-node open implicitly acquires DRM master; SETCRTC requires that
ownership, but dumb allocation does not. Minigbm now releases implicit master
on ADBE primary-node opens, and drmfb retries opening the primary node for
up to five seconds until it acquires master, logging success or timeout.
Other drivers retain their prior behavior; device permissions are unchanged.
Both patches apply to the pinned sources, but actual master ownership on
the phone has not been independently confirmed and hardware testing remains.
No kernel change is needed.

## On-device follow-up: display works, but no touchscreen

The DRM master build displays LineageOS's welcome screen. ADB reports
sys.boot_completed=1 and an enabled eDP controller. However, /proc/bus/input/devices
lists only gpio-keys. The apple-z2 driver registered the touchscreen briefly
and then failed its probe with ENOENT for apple/n69-fwstart.z2fw; AOP and
SmartIO firmware also failed early. All three firmware files exist later
under /vendor/firmware. The previous finish hook packed only files in its
newc archive, omitting the parent directories required by the kernel's
initramfs unpacker. Archive actual directories before their contents, and
test the parsed newc headers and parent order, not just filename substrings.
Only the installer image needs repackaging; no kernel or Android compilation
is necessary. Touch on the fixed image is not yet verified. Frame skips
and failing vblank waits also indicate a separate rendering performance issue.
