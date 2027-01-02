#!/usr/bin/env bash
# Apply a device-tested, standalone Vulkan HAL to a COPY of stage-images'
# vendor filesystem; no Android source sync/build, no changes to the stable
# release. The separate installer uses the original system and kernel images.
set -euo pipefail
: "${GITHUB_WORKSPACE:?}"
folder=$(realpath "${1:?fetched stage folder}")
driver=$(realpath "${2:?tested PowerVR HAL}")
audio=""
if [[ -n ${3:-} ]]; then audio=$(realpath "$3"); fi
work=$(mktemp -d)
mnt="$work/mnt"; img="$work/vendor.img"
mkdir "$mnt"
cleanup() {
    if mountpoint -q "$mnt"; then sudo umount "$mnt"; fi
    rm -rf "$work"
}
trap cleanup EXIT
zstd -dq --sparse "$folder/vendor.img.zst" -o "$img"
# Android ext4 images can have shared_blocks, which precludes writable mount.
if sudo dumpe2fs -h "$img" 2>/dev/null | grep '^Filesystem features:' | grep -qw shared_blocks; then
    rc=0
    sudo e2fsck -fy -E unshare_blocks "$img" || rc=$?
    (( rc <= 1 ))
fi
sudo mount -o loop,rw "$img" "$mnt"
# Keep SwiftShader's APEX in the stable image. In this experimental copy only,
# remove its bootstrap init script by removing the APEX containing it; the
# APEX otherwise forces ro.hardware.vulkan=pastel and ro.vulkan.apex early.
apex="$mnt/apex/org.lineageos.device.graphics.vulkan.swiftshader.apex"
[[ -f "$apex" ]]
sudo rm "$apex"
# Preserve existing HAL metadata and same-process HAL SELinux file type.
hal="$mnt/lib64/hw/vulkan.powervr_mesa.so"
sudo cp --preserve=mode,ownership,xattr "$mnt/lib64/hw/gralloc.minigbm.so" "$hal"
sudo sh -c 'cat "$1" > "$2"' _ "$driver" "$hal"
if [[ -n "$audio" ]]; then
    sudo sh -c 'cat "$1" > "$2"' _ "$audio" "$mnt/lib64/hw/audio.primary.n69.so"
else
    # Retain the audio from the matching newly built Android image.
    sudo cp "$mnt/lib64/hw/audio.primary.n69.so" "$work/audio-original.so"
    audio="$work/audio-original.so"
fi
sudo python3 - "$mnt/build.prop" <<'PY'
from pathlib import Path
import sys
p=Path(sys.argv[1])
drop={"ro.hardware.vulkan","ro.vulkan.apex","ro.cpuvulkan.version","ro.opengles.version"}
lines=[line for line in p.read_text().splitlines() if line.partition("=")[0] not in drop]
lines.extend(["ro.hardware.vulkan=powervr_mesa","ro.opengles.version=196609"])
p.write_text("\n".join(lines)+"\n")
PY
# Do not advertise the old software renderer's GLES conformance level for an
# experimental, non-conformant PowerVR HAL.
sudo rm -f "$mnt/etc/permissions/android.software.opengles.deqp.level-latest.prebuilt.xml"
# Preserve inode metadata while updating early zram config.
sudo sh -c 'cat "$1" > "$2"' _ "$GITHUB_WORKSPACE/device/apple/n69/etc/fstab.n69" "$mnt/etc/fstab.n69"
sudo sh -c 'cat "$1" > "$2"' _ "$GITHUB_WORKSPACE/device/apple/n69/etc/init.n69.rc" "$mnt/etc/init/hw/init.n69.rc"
sudo sync
sudo umount "$mnt"
sudo e2fsck -fn "$img"
# Validate exact contents of the copied filesystem.
debugfs -R "dump /lib64/hw/vulkan.powervr_mesa.so $work/driver-check.so" "$img" 2>/dev/null
cmp "$driver" "$work/driver-check.so"
debugfs -R "dump /lib64/hw/audio.primary.n69.so $work/audio-check.so" "$img" 2>/dev/null
cmp "$audio" "$work/audio-check.so"
debugfs -R 'cat /build.prop' "$img" 2>/dev/null | grep '^ro.hardware.vulkan=powervr_mesa$'
zstd -q -T0 -12 "$img" -o "$folder/vendor.img.zst.new"
zstd -t "$folder/vendor.img.zst.new"
mv "$folder/vendor.img.zst.new" "$folder/vendor.img.zst"
python3 - "$folder" <<'PY'
from pathlib import Path
import hashlib,sys
p=Path(sys.argv[1]); summ=p/'SHA256SUMS'
lines=summ.read_text().splitlines()
with (p/'vendor.img.zst').open('rb') as f:
    digest=hashlib.file_digest(f,'sha256').hexdigest()
summ.write_text('\n'.join(digest+'  vendor.img.zst' if x.endswith('  vendor.img.zst') else x for x in lines)+'\n')
PY
