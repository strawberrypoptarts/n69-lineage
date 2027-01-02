# LineageOS 22.2 for the iPhone SE (S8003)

[Latest installer](https://github.com/GardenDroid/gardendroid/releases/latest) · [Hardware status](https://gardendroid.github.io/devices/iphonese1.html) · [Contribute](CONTRIBUTING.md) · [Agent instructions](AGENTS.md) · [Bring-up guide](https://gardendroid.github.io/bring-up.html)

Android 15 Go on the iPhone SE 1st generation with the TSMC A9, board **n69** (S8003; board
file `device/apple/n69`), on top of [Orchard Linux](https://orchardlinux.org/)'s Linux 7.4
kernel (apple-16k, 16 KB pages). **Experimental.** [A device photo](https://gardendroid.github.io/assets/img/iphonese1-photo.jpg) shows Android Settings on N69 build 22.2-20270101. Physical installation through the new CLI remains unverified.

## Device builds by RAM

Run `python3 scripts/check-ram.py n69` with Python 3.11+ to check the port manifest, branch and product flags before building.

| Physical RAM | LineageOS | Android | Examples |
| --- | --- | --- | --- |
| 4 GB or more | 22.2 | Android 15 | iPhone XS, iPad Pro 12.9-inch (2015) |
| 2–3 GB | 22.2 | Android 15 Go | iPhone 6s, iPad 7 |
| 1 GB | 19.1 | Android 12L | iPhone 5s, iPad 4 |
| 512 MB | 15.1 | Android 8.1 Oreo | iPhone 4s, iPad 2 |

Confirm the exact variant and its installed physical RAM before choosing a build. Storage capacity, free memory, CPU architecture and page size cannot override the table. If RAM is unknown, falls outside these tiers or conflicts with the build, stop and report the discrepancy. Examples show targets only. Check board support separately.

Every 512 MB device requires LineageOS 15.1 (Android 8.1 Oreo) with [Oreo’s low-memory defaults](https://github.com/LineageOS/android_build/blob/lineage-15.1/target/product/go_defaults_common.mk). Every 1 GB device requires LineageOS 19.1 (Android 12L) with low-memory optimizations. For both tiers, inherit `go_defaults.mk` before the base product and verify `ro.config.low_ram=true` before packaging. For 12L, also set `PRODUCT_TYPE := go`. Keep the public names Android 8.1 Oreo and Android 12L.

## GardenDroid installer

Check `gardendroid info --device n69` and `gardendroid devices --device n69`. Follow the [CLI instructions](https://github.com/GardenDroid/gardendroid#readme) for prepared storage and DFU. Back up first. Installation replaces Android or Linux. Keep private data off the device.

### Device quirks

The CLI uses the [experimental PowerVR image](https://github.com/GardenDroid/n69-lineage/releases/tag/installer-n69-gpu-test). Rendering artifacts are possible. The N69u and N41 resize route are unsupported. A computer is needed after restart.

It is a port of the ideas of [lineage-n41](https://github.com/GardenDroid/lineage-n41) (LineageOS 19.1 on the iPhone 5):
a first stage in the initramfs that mounts `system.img` and `vendor.img` as loop devices from
the Linux partition, the kernel and first stage built in their own workflow, and only
`system.img` + `vendor.img` built by the Android workflow.

## What is in here

| Part | What |
|---|---|
| `kernel/` | `android.config` merged over `orchard_apple16k_defconfig` + `build.sh` (Image.gz, DTB) |
| `initramfs/` | first stage (`init.c`, adapted from n41): `/android/{system,vendor}.img`, logs over USB, test in QEMU |
| `device/apple/n69/` | the phone: board/product makefiles, init/fstab/ueventd, `wifi/` (BCM43452, brcmfmac), `bluetooth/` (BCM4345, hci0), `audio/` (CS35L19 loudspeaker, HIDL audio 7.1), `sensors/` (AOP accel/gyro via IIO), `light/` (DWI backlight) |
| `patches/` | `frameworks/opt/net/wifi`: a `n69` vendor HAL slot in `libwifi-hal`; `external/minigbm`: ADBE dumb-buffer backend |
| `local_manifests/` | `device/mainline/common`, `hardware/mainline`, `external/linux-firmware-mainline` |
| `.github/workflows/` | `1 Kernel`, `3 Android` (relay build like the r5q CI), `Installer`, `Probe runner capacity` |
| `tuxidroid.py`, `devices/n69/port.toml`, `installer/` | host CLI and device-side installer for testers (`install n69`, `start n69`) |
| `tools/make-image.py`, `image/`, `tests/` | Orchard install image for arm64 (aarch64) and the installer tests |

## Bring-up choices

- **Graphics**: SwiftShader Vulkan + ANGLE EGL, `minigbm` (AIDL allocator) and the `drmfb`
  composer from `device/mainline/common` (`TARGET_INITIAL_BRINGUP := true`). The separate PowerVR test image uses hardware acceleration. The kernel names its display pipe `adbe` and
  supports GEM DMA dumb buffers; this fork registers the generic linear dumb backend for it.
  Actual scanout/format compatibility still needs on-device testing.
- **Sound**: speaker only, card `iPhone Speaker` (CS35L19). Microphones/earpiece not wired.
- **Modem/RIL, camera, video decode**: not included yet.
- **SELinux**: permissive (`androidboot.selinux=permissive`), adb asks nothing.
- **16 KB userspace**: ELF segments aligned to 16 KB (`PRODUCT_MAX_PAGE_SIZE_SUPPORTED=16384`) and
  Scudo as the allocator (`MALLOC_SVELTE=false`, `MALLOC_LOW_MEMORY=false` after the mainline/common
  include: Go's jemalloc aborts on the 16 KB kernel with `Unsupported system page size`). Bionic is
  built without the compile-time `PAGE_SIZE` macro, so Scudo gets the page size at runtime.
- **64-bit ART**: inherit `core_64_bit_only.mk` before `full_base.mk` so the product
  selects `zygote64` and `dex2oat64`. Android 15 ART can fall back to imageless
  execution on 16 KB kernels; do not remove its 4 KB boot-image-loading guard blindly.

## Alternative developer installation on Orchard Linux

Once `stage-kernel` and `stage-images` exist, a tester needs the iPhone SE (S8003, n69) running
an installed [Orchard Linux](https://orchardlinux.org/) (e.g. Omarchy A), connected to the
computer with Orchard's tool installed, and Python 3.11+ on the computer:

```sh
./tuxidroid.py install n69     # fetch the releases, copy them over, run installer/install.sh on the phone
# restart the phone into iOS, then:
./tuxidroid.py start n69       # orchard launch --entry tuxidroid-<root>-22.2
```

- `tuxidroid.py fetch n69 [--output DIR]` only makes the image folder (downloads + checksums);
  `install` does that too if needed. `install` copies files with `orchard push` and runs
  `installer/install.sh` as root on the phone (through `sudo -n` / `doas -n`, or tells you the
  one command to type in `orchard shell`).
- `installer/install.sh` adds `/android/system.img`, `/android/vendor.img` and the boot entry
  `tuxidroid-<root>-22.2` (kernel, DTB, and the first stage with the phone's own AOP, touch and
  Wi-Fi/Bluetooth firmware packed into the initrd), leaving iOS, Linux and the default entry
  alone. Running it again with newer images replaces Android's images and keeps `/android/data`.
  Refuses a phone that is not an n69, a Linux Orchard did not install, damaged files, or missing
  firmware.
- **Orchard install image (aarch64):** the `Installer` workflow (dispatched after the two build
  releases exist) fetches the builds, runs `tools/make-image.py` with Orchard's apple-16k
  platform layer, tests the result in a chroot under qemu-user (`tests/image-test.sh`), and
  publishes `root.blocks.zst`, `root.map.json`, `release.toml` and `index.toml` as the
  `installer-n69` prerelease. With Orchard's tool that is
  `orchard install https://github.com/GardenDroid/n69-lineage/releases/download/installer-n69/release.toml --no-split`
  (from a computer with Orchard's tool and its apple-16k platform layer; the release is just its
  root, so Orchard supplies the platform layer, install tools and board data). It installs
  Android as its own system through Orchard's USB installer — no Orchard Linux needed first —
  and makes its boot entry the default, so `orchard launch --device n69` starts it (and
  `orchard launch --list --device n69` shows the entry `android-<root>-22.2`).
- Tests: `python3 -m unittest tests/test_installer.py` (port file, device-side installer,
  firmware packing), and `tests/test_finish.py` with `ORCHARD_BOOT_ENTRIES` pointing at Orchard's
  `boot-entries`.

## How it starts

Same model as the iPhone 5 port: the kernel (`Image.gz`), DTB (`s8003-n69.dtb`) and first stage
(`initramfs.cpio`) are started by Orchard/m1n1 (RAM boot with `orchard run`, or an installed
entry through `scripts/install-beside.sh`). `/android` on the Linux root partition holds
`system.img`, `vendor.img` and `data/`.

## Build

Everything is built on GitHub Actions, started by hand. `versions.env` pins what is downloaded.

| Workflow | Makes | Release |
|---|---|---|
| 1 Kernel | `Image.gz`, `n69.dtb`, `config.txt`, first stage; starts them in QEMU (aarch64) | `stage-kernel` |
| 3 Android | `check`: reads the makefiles. `parts`: core from source. `hals`: the port's HALs. `images`: `system.img` and `vendor.img` as a relay over jobs; before publishing, `scripts/verify-images.py` checks that libc uses Scudo (not jemalloc) and that sampled system/vendor ELFs are 16 KB aligned | `stage-images` |
| Probe runner capacity | disk/RAM the free runner really gives after cleanup | none |

Run `1 Kernel` first if the kernel changed, then `3 Android` with goal `images`.
The fork can restore a compatible prior state release using `state_tag` and
`state_repo`; external state is read-only, and the installer is queued after
verified Android images are published. The original kernel, DTB and initramfs
are unchanged for the first fork build.

## Licence

Apache 2.0; patches keep the licence of what they change. See [NOTICE](NOTICE). No Apple file
is in this repository or its releases. Ported in part from n41-lineage (Apache-2.0).
