# Android PowerVR support

`patches/0001-pvr-android-ahb.patch` is the Android PowerVR patch from
[imusingwinxp-ops/iPhone-SE-Android15](https://github.com/imusingwinxp-ops/iPhone-SE-Android15/blob/8ce94167f1de238e21121ecc227c7afb3e3c7a81/patches/mesa/0001-pvr-Android-support.patch),
revision `8ce94167f1de238e21121ecc227c7afb3e3c7a81`. Its new source files are
explicitly MIT-licensed in the patch and retain their original copyright and
SPDX notices (iPhone-SE-Android15 contributors, derived from PanVK Android
support, Copyright 2025 Google LLC). Mesa's existing MIT-licensed files keep
their licences. The patch applies without fuzz to our later pinned Mesa
commit.

The same patch is applied by the full Android build and the standalone NDK
GPU workflow, followed by our previously validated Clang and Android
compatibility fixes. The NDK workflow makes only the device-test HAL;
it never publishes a bootable image or changes the phone's default renderer.
