# LineageOS 22.2 for the iPhone SE (S8003)

Android 15 (Go) on the iPhone SE 1st generation with the TSMC A9, board **n69** (S8003; board
file `device/apple/n69`), on top of [Orchard Linux](https://orchardlinux.org/)'s Linux 7.4
kernel (apple-16k, 16 KB pages). **Bring-up build, experimental, not tried on a phone yet.**

It is a port of the ideas of [n41-lineage](../n41-lineage) (LineageOS 19.1 on the iPhone 5):
a first stage in the initramfs that mounts `system.img` and `vendor.img` as loop devices from
the Linux partition, the kernel and first stage built in their own workflow, and only
`system.img` + `vendor.img` built by the Android workflow.

## What is in here

| Part | What |
|---|---|
| `kernel/` | `android.config` merged over `orchard_apple16k_defconfig` + `build.sh` (Image.gz, DTB) |
| `initramfs/` | first stage (`init.c`, adapted from n41): `/android/{system,vendor}.img`, logs over USB, test in QEMU |
| `device/apple/n69/` | the phone: board/product makefiles, init/fstab/ueventd, `wifi/` (BCM43452, brcmfmac), `bluetooth/` (BCM4345, hci0), `audio/` (CS35L19 loudspeaker, HIDL audio 7.1), `sensors/` (AOP accel/gyro via IIO), `light/` (DWI backlight) |
| `patches/` | `frameworks/opt/net/wifi`: a `n69` vendor HAL slot in `libwifi-hal` |
| `local_manifests/` | `device/mainline/common`, `hardware/mainline`, `external/linux-firmware-mainline` |
| `.github/workflows/` | `1 Kernel`, `3 Android` (relay build like the r5q CI), `Probe runner capacity` |

## Bring-up choices

- **Graphics**: SwiftShader Vulkan + ANGLE EGL, `minigbm` (AIDL allocator) and the `drmfb`
  composer from `device/mainline/common` (`TARGET_INITIAL_BRINGUP := true`). Orchard's
  PowerVR driver + Mesa are not used yet.
- **Sound**: speaker only, card `iPhone Speaker` (CS35L19). Microphones/earpiece not wired.
- **Modem/RIL, camera, video decode**: not included yet.
- **SELinux**: permissive (`androidboot.selinux=permissive`), adb asks nothing.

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
| 3 Android | `check`: reads the makefiles. `parts`: core from source. `hals`: the port's HALs. `images`: `system.img` and `vendor.img` as a relay over jobs | `stage-images` |
| Probe runner capacity | disk/RAM the free runner really gives after cleanup | none |

Run `1 Kernel` first, then `3 Android` with goal `check`, then `hals`, then `images`.

## Licence

Apache 2.0; patches keep the licence of what they change. See [NOTICE](NOTICE). No Apple file
is in this repository or its releases. Ported in part from n41-lineage (Apache-2.0).
