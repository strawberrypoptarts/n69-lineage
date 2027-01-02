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

## Combined next build (not dispatched)

* ZRAM: on-device zram0 exists with size 0 and no active swap. The exact pinned
  Android 15 fs_mgr FstabEntry defaults max_comp_streams to 0. Its swapon_all
  attempts to open the obsolete max_comp_streams sysfs attribute for any
  nonnegative value and skips the swap entry if that fails. The pinned parser
  accepts a signed integer; use max_comp_streams=-1 to skip that attribute.
  Keep the existing 1 GiB logical compressed swap size and LZ4 algorithm.
* Wi-Fi: the live brcmfmac driver found the chip, firmware and calibration,
  wlan0 came up, and the vendor HAL started. Supplicant reported ENOENT while
  copying its config to /data/vendor/wifi/wpa/wpa_supplicant.conf. Create that
  hierarchy during post-fs-data, when /data/vendor exists, and restore its
  labels. Do not change the radio firmware, regulatory settings or HAL.
* Touch/audio: the previous firmware archive parent-directory correction is
  included. Also retry the exact unbound AOP, SmartIO, touchscreen and GPU
  devices after mounting the installed firmware, while still in the first
  stage. Never unbind working hardware. Restore the normal firmware path
  before switching root. The failed SmartIO DMA probe explains why ALSA
  could not register the speaker and headset, but playback still requires a
  hardware test. Microphone/headphone routing is not implemented by our HAL.
* GPU: Orchard's pinned kernel includes the Apple G5P backend but defconfig
  left DRM_POWERVR=m; build.sh ships no modules. Build PowerVR and Apple
  support in, expose both DRM nodes, select the ADBE primary by driver name,
  and prefer its render node in minigbm instead of assuming minor numbers.
  Vectorize the existing scanout conversion using AArch64 NEON; tested both
  channel orders for all widths 1..129 on arm64, including scalar tails.
  This enables a kernel GPU bring-up test, **not** Android GPU acceleration.
  The Orchard Mesa fork targets desktop Linux; its pinned Android makefile
  lacks an Imagination Vulkan module mapping, and its PowerVR WSI has no
  Android-specific integration verified here. Keep working SwiftShader + ANGLE
  until an Android Vulkan HAL is compiled and tested (native Android buffers,
  DMA-BUF import/export, synchronization, 16 KiB alignment). Do not swap in
  desktop glibc libraries or claim accelerated rendering.

No workflow was dispatched for this combined changeset. The kernel must be
rebuilt because the GPU is now built in, then Android can reuse its completed
out/ state. The previous installer-only firmware release completed separately.
The patches apply to the pinned sources, firmware and image unit tests pass,
and the isolated firmware retry helper passes strict C syntax checking.
Full installation tests could not run on the local Python 3.9 (tomllib is
unavailable); CI has Python 3.12. Hardware testing remains outstanding.

## Combined build on-device result

User confirms touchscreen and Wi-Fi work. Live ADB confirms touch input
registration, 1 GiB zram swap active, both ALSA cards (iPhone Speaker and
iPhone Headphones) and the PowerVR driver bound to 201000000.gpu. ADBE
is card0, PowerVR is card1 with renderD129. The GPU devfreq table is
340/474/550/723 MHz. SurfaceFlinger still reports ANGLE/SwiftShader
because ro.hardware.vulkan=pastel; the kernel GPU alone does not render Android.

Speaker HAL logged "cannot set hw params: Invalid argument". The live
device tree reports apple,s8000-mca-tdm on the speaker MCA, and the exact
pinned kernel's s8000_tdm_mca_hw specifies channels=1 and S16_LE playback
at 48000 Hz. Its optional wider haptic layout is not enabled.
The Android HAL had requested two physical channels. Keep the Android
stream stereo, mix down to a mono ALSA PCM and write two bytes per output
frame. No changes to speaker protection, gain or kernel are necessary
for this channel correction. Actual sound still requires hardware testing.

A separate GPU-only build goal now pins Orchard Mesa's A9-capable G5P
source, selects its Imagination Vulkan driver in the AOSP Mesa cross-build,
adds its Android HAL module filename mapping, and guards the desktop-only
Wayland swapchain setting. It checks the resulting ELF for AArch64 16 KiB
segment alignment and HMI (the Vulkan HAL module symbol). It also compiles
the mono audio HAL. The experiment does not publish or replace any
Android image and never selects the experimental Vulkan driver at boot.
A successful compile is only the first checkpoint; device enumeration,
command submission, native buffer import, Android fences/AHB and ANGLE
presentation must be validated before the renderer can change.

### PowerVR Android bring-up follow-up
The first isolated GPU build failed in Mesa configuration: its G5P shader
generation requires CLC and the Android cross build disables LLVM. The next
experiment builds the two native Mesa shader tools with LLVM 18, then uses
those tools from the Android cross build. It also enables Android native-buffer
import for single-plane linear gralloc/DMA-BUF images using Mesa's common
fence/import runtime; the generic image destructor owns imported memory.
The default renderer remains untouched. Successful compilation and Android
HAL symbol checks do not prove GPU rendering or full AHardwareBuffer/ANGLE
interop. Verify those on the device before promoting this HAL.

The next GPU experiment (53163050523) successfully passed the host CLC
compilation and Android CLC configuration. It failed when Meson tried to
link the target PowerVR compiler into the host pco_clc executable.
Both pco_clc and pdsc_precomp are now explicitly built on the runner and
selected with Mesa's precomp-compiler=system option on Android.

Run 53168570723 built all four native generators and successfully configured
the target Mesa build (692 Ninja steps). Its first target compile failure was
the Orchard musl default-stack workaround, which called
pthread_setattr_default_np on Bionic. Restrict that workaround to non-Android
Linux. The next build uses Ninja keep-going mode to report independent errors
in one run, uploads Mesa diagnostics on failure, and caches the validated
native generators separately from the Android build outcome.

Run 53173582742 compiled 688 of 692 Meson/Ninja steps and reported just
two independent errors, both const-discarding pointer conversions in
the pinned Orchard source: g5p_texel_backend.h and pvr_arch_g9p_gfx.c.
The NIR texture access is now read-only through the const-aware source
index helper; the multiview callback takes a mutable local copy as its
void* context. No diagnostics were suppressed. The Bionic threading
fix and new Android native-buffer code both compiled. Final linking and
on-device operation remain unverified.

### Reference-port integration and on-device PowerVR tests

Reviewed `imusingwinxp-ops/iPhone-SE-Android15` at
`8ce94167f1de238e21121ecc227c7afb3e3c7a81` and `vgs499p/n41-lineage`.
The SE reference's MIT-licensed native-buffer patch applies to the pinned
Mesa revision; see `mesa/README.md` for attribution. The n41 A6/SGX kernel,
32-bit userspace, HWC and peripherals are not interchangeable with n69.
The n41 launcher/wificond workarounds did not match the working n69 launcher
and Wi-Fi; Android 15 already posts overlay changes to a handler and has
the lmkd pidfd EPOLLHUP handling. No redundant framework changes were made.

Standalone NDK run 53187147737 produced an AArch64, 16 KiB-aligned
PowerVR Vulkan HAL. On the iPhone SE, direct Vulkan compute, ANGLE ES 3.1
triangle rendering, shader rendering into a gralloc AHardwareBuffer,
CPU inspection of that shared buffer, and sampling it back into an ANGLE
framebuffer all passed (composition test from run 53187995167).
Direct glReadPixels from the imported framebuffer still returned stale
pixels; the driver is not Vulkan-conformant. Full Android framework rendering
and presentation remain to be tested with the driver in the vendor namespace.

The GPU test installer changes only a copy of the existing staged vendor
filesystem, retaining the working system/kernel. It selects PowerVR instead
of the SwiftShader APEX, includes the compiled mono ALSA HAL correction, and
configures a 2 GiB logical zram device with swappiness 150 before zygote.
Audio playback and the new zram configuration require on-device verification.
The existing stable installer remains available and is not republished by
this workflow. Repacking an image does not test real device boot; do not
promote the experimental installer until normal UI, GPU, audio and swap
checks pass.

### Hardware GPU installer: first full UI observations

PowerVR is active in the real SurfaceFlinger GLES renderer; speaker audio
works, and `/proc/swaps` confirms the 2 GiB zram device. The full UI is not
stable: repeated Home/app transitions abort SurfaceFlinger's RenderEngine
when Skia requests a writable RGB565 (format 4) 512x908 task snapshot.
The A9's format table advertises RGB565 sampling but not color rendering.
Use an n69 product overlay for `config_use16BitTaskSnapshotPixelFormat=false`
to request RGBA8888, which passed the on-device rendering/composition tests.
Icon loss after framework restarts may be related to the known GPU readback
issue; it still needs separate investigation after eliminating those crashes.

The real power_supply driver reports the battery capacity and voltage; the
Cuttlefish APEX had instead reported synthetic battery readings. Select the
mainline default AIDL health HAL which reads Linux battery/charger data.

The onboard Apple NVMe SSD and /data work. Android's emulated storage failed
because CONFIG_FUSE_FS=m in a module-less installed kernel; enable built-in
FUSE and keep passthrough enabled. This should also address the sound picker
exception (`Volume external_primary not found`). A separate media.extractor
crash in libcutils' memfd probe needs a narrowly scoped seccomp policy update
for non-executable memfd creation, sizing, and seals, not disabled sandboxing.
All three changes require new artifacts and actual phone verification.

### Invisible icons and rescue reboot

The launcher process (2452, RenderThread 2689) logged seven rejected
120x120 icon copies into linear gralloc buffers padded to stride 128:
`no CPU mapping of a tracked memory binding covers ...`. SystemUI and
Settings also rejected CPU clears of imported scanout/window buffers.
The pinned kernel's `pvr_gem_mmap()` checks the PVR-specific CPU access
flag before delegating imported dma-bufs to their exporter. Use the
imported object's original PRIME dma-buf for CPU mapping instead of the
PVR mmap ioctl; existing GPU fences still order the CPU transfer commands.
Do not change the kernel's native PVR allocation permissions.

The captured logs also contain 380 refused 4-sample S8 stencil transfers.
The A9 transfer implementation explicitly only supports one-sample
stencil/depth planes, so narrow both Vulkan global and per-format depth/
stencil sample capabilities. Color MSAA remains enabled. The regression
smoke program now verifies every pixel of a 120x120 icon-like upload with
padded stride, then renders and reads back the same buffer and samples it
for composition; readback failure is no longer just a warning. The direct
Vulkan smoke test checks depth/stencil sample capability reporting.

After the user restarted the phone, Android reported `reboot,rescueparty`
and a rescue boot count of 1. This supports repeated framework crash
recovery rather than a confirmed kernel panic. The earlier RGB565 task
snapshot fix remains necessary. No browser-specific kernel crash trace
was recovered; these driver fixes still require a standalone on-device
regression test and a rebuilt installer for full UI validation.

### On-device regression: imported buffer mapping

Tested run 53191852394 on the actual n69 with the corrected explicit HAL
redirect from run 53192808286. The test now proves its override was invoked
before accepting the renderer identity. The installed HAL produced 14,400
wrong pixels out of 14,400 in the icon upload, and direct framebuffer GL
readback returned the old contents. The new HAL produced **zero** wrong
pixels, reported the expected green GL readback, passed CPU inspection and
texture sampling/composition, and returned zero. Five additional trials
also passed every pixel and all the readback/composition assertions. The
standalone Vulkan test verified 4096 queue-fill words and 4096 compute
shader outputs. This demonstrates the specific icon-transfer and pixel
readback faults are fixed at the HAL level, not merely hidden in Launcher3.

The direct driver query did expose a further discrepancy: S8 format limits
were single-sample but global framebuffer depth/stencil flags still
advertised 4x, because `pvr_g5p_msaa_limits()` overwrites the generic flags.
`0003-pvr-g5p-final-stencil-limits.patch` fixes that final device-specific
hook and the corresponding per-format calculation. Run 53192817142 builds
that follow-up; validate it with the same strict test before packaging.
No files in the phone's installed system/vendor partitions were changed.

Final follow-up run **53192817142** passed both strict tests on the phone.
Vulkan reports color sample mask 0x5 (1x/4x), depth 0x1, stencil 0x1,
and S8 format mask 0x1; the 4096-word queue fill and 4096-invocation compute
shader both passed. ANGLE selected the new HAL explicitly, reports hardware
GLES 3.1, verified all 14,400 uploaded pixels, correct direct GL readback,
correct CPU-visible green/blue pixels and correct sampled composition.
This is the driver artifact to use for the next experimental installer.
The complete Android UI with the snapshot, real health, FUSE and media
extractor fixes is not tested until a new combined image boots.

### 16 GB n69 hardware audit (2027-01-01)

Observed on the running PowerVR test image, without rebuilding or flashing:

- Physical NVMe namespace reports 31,250,000 512-byte sectors (16,000,000,000
  bytes), while vold advertises 32,000,000,000 bytes. Android's loop-mounted
  images share the same backing NVMe. The n69 vold patch reads the physical
  namespace size, falling back to the previous implementation if unavailable.
- Lineage's home action value 2 means recent apps; the live Lineage settings
  provider accepted it. The lineage-sdk patch also advertises Home and makes
  double-tap recents the default. Physical double-tap still needs testing.
- Gestural navigation mode 2 was active but config_showNavigationBar was false
  and EdgeBackGestureHandler was unattached/disabled. Enable the navigation
  bar in the existing resource overlay, to be tested after rebuild.
- Audio policy used non-fixed speaker volume and differing attenuation values,
  but the custom HAL returned ENOSYS for stream volume. Added bounded software
  channel gain for direct volume requests, without increasing amplifier gain.
  Actual loudness response still requires listening tests.
- Camera firmware files exist; the ISP platform device is unbound and there
  are no V4L2 capture nodes. The pinned kernel ISP driver was configured as
  a module that the Android image doesn't ship. Enable built-in media/ISP and
  late reprobe. The pinned A9 ISP is NV12 with 64-byte row padding, whereas
  the AIDL external HAL only accepted MJPEG/Z16. Add NV12 support with
  stride/size validation and retain camera mute. External camera provider
  and permission XML are enabled. This is experimental camera enumeration
  and capture, not a complete native front/rear metadata or controls port.
- The correct haptic actuator is PWM-vibrator, not speaker audio. Orchard
  Linux PR #798 supplies the board nodes, supported PWM controller and
  constrained duty cycle; port its code/DT changes and explicitly enable
  PWM and FF_RUMBLE built-in. Switch Android to the GloDroid FF HAL and
  stop advertising amplitude/composition capabilities it cannot implement.
- Android thermal service reported HAL Ready: false. Kernel zones reported
  about 49–53 C SoC, with battery up to 40.4 C. USB advertised 500 mA,
  and net battery current was sometimes negative. Kernel charger reduces
  current at 40 C and disables charge at 45 C; preserve these protections.
  A new V3 read-only thermal HAL reports real zones, thresholds and cooling
  states. Antutu's incorrect temperature is not proof of a sensor defect.
  Mainline suspend_blocker is running and a third-party battery-monitor app
  held a partial wake lock. The app was force-stopped with user consent.
  Later the battery read 37.8 C and +339 mA. Rooted ADB was unavailable, so
  suspend/wake has not been tested. Add an opt-in suspend property, default
  off, for an explicit future test; do not change the charge-current ceiling.
- Physical poses confirmed raw X negative with Home at right, raw Y negative
  upright, raw Z negative screen up. Negate all accelerometer axes to match
  Android; keep gyro transform unchanged until separate angular verification.
- Live Discord GIF reproduction showed c2.android.avc.decoder with raw
  pixel format 35 followed by an HWUI RenderThread fatal:
  Invalid GrBackendTexture, 512x498 (previous 512x270 and 384x374).
  G5P does not implement multiplanar YUV sampling. Add n69-only TextureView
  compatibility: acquire producer fence on CPU, map nonprotected 8-bit YUV
  planes, convert to immutable RGBA, then let Skia draw normally using GPU.
  Skip unmap-able/protected frames rather than trying to import unsupported
  YUV. This is a targeted software conversion, not hardware YUV support,
  and is not yet device-tested. Add optional synthetic AHB tests for
  media-sized RGBA sampling and YUV plane write/read mapping.
- Roblox black character materials remain undiagnosed. The GIF fix is not
  evidence that 3D material rendering is fixed. Avoid driver-wide capability
  changes without a reproducible texture/shader failure. Add an optional ETC1
  sampling color check to isolate one possible compressed texture issue.

Validation: source patch dry-runs against matching Lineage and pinned kernel
files, host thermal threshold unit test, XML parsing, git diff --check,
installer finish/image verification tests (11 passed, 2 skipped). The
remaining installer suite requires Python >=3.11 (host uses 3.9). The
combined Android and kernel changes are not compiled or boot-tested.

Kernel run 53224821256 compiled the built-in camera driver but failed final
linking: vb2_core_* symbols were missing, because the ISP selected just
VIDEOBUF2_V4L2 and the core remained modular. Patch the ISP Kconfig to
select VIDEOBUF2_CORE as well, and require both symbols built-in in the
checked Android configuration. The ISP supplies its own memory operations;
no need to enable the unrelated DMA-contig/SG allocators built-in.

Kernel run 53226585309 linked successfully; its QEMU smoke test failed before
reaching TEST RESULT PASS. The old test printed only three matching serial
lines, not the cause. Keep full serial output, retry the identical compiled
kernel with initcall tracing, retain diagnostics and bootable artifacts on
failure, and require the normal smoke test to pass before release publication.
No cause for this boot failure has been demonstrated yet.
