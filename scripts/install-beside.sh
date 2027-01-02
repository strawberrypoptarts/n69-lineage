#!/bin/sh
# install-beside.sh FILES: runs as root on the phone, in the Linux Orchard installed there.
# FILES holds Image.gz, n69.dtb, initramfs.cpio, system.img.zst and vendor.img.zst.
# Adds Android beside that Linux: two images in /android and a boot entry of its own, as
# Orchard's docs/boot-contract.md describes. Leaves the default entry, the Linux and the
# partitions alone. "install-beside.sh --remove" takes it off again, Android's data included.
set -eu
R=${ROOT:-}                      # only for tests
[ -r "$R/etc/orchard/boot-entry" ] || { echo "not a system Orchard installed"; exit 1; }
opts=$(sed -n 's/^options=//p' "$R/etc/orchard/boot-entry")
case " $opts " in *' root=PARTUUID='*) ;; *) echo "its boot entry names no PARTUUID"; exit 1 ;; esac
uuid=${opts#*root=PARTUUID=}; uuid=${uuid%% *}
token=lineage-${uuid%%-*}; version=22.2; id=$token-$version
entry=$R/boot/loader/entries/$id.conf; files=$R/boot/$token; images=$R/android
if [ "${1:-}" = --remove ]; then
    rm -f "$entry"; rm -rf "$files" "$images"; echo "Removed $id"; exit 0
fi
from=${1:?usage: install-beside.sh FILES | --remove}
for f in Image.gz n69.dtb initramfs.cpio system.img.zst vendor.img.zst; do
    [ -f "$from/$f" ] || { echo "missing: $from/$f"; exit 1; }
done
# Firmware Orchard's installer made from the phone's own iOS: AOP (sensors) and touch
for f in apple/aop-s8000.bin apple/n69-fwstart.z2fw; do
    [ -f "$R/lib/firmware/$f" ] || { echo "no $f in /lib/firmware (run Orchard's firmware recipe)"; exit 1; }
done
# 3 GiB of images and 1 GiB for Android's data
free=$(df -Pk "$R/" | awk 'NR==2 {print $4}')
[ "$free" -ge 4718592 ] || { echo "needs 4.5 GiB free, there is $((free / 1024)) MiB"; exit 1; }

mkdir -p "$images" "$files/$version" "$R/boot/loader/entries"
for i in system vendor; do
    zstd -dqf --sparse "$from/$i.img.zst" -o "$images/$i.img.new"; mv "$images/$i.img.new" "$images/$i.img"
done
cp "$from/Image.gz" "$files/$version/linux"
cp "$from/n69.dtb" "$files/$version/s8003-n69.dtb"
cp "$from/initramfs.cpio" "$files/$version/initrd"
# No fbcon=map:9: the screen shows why a start failed
cat > "$entry.tmp" <<X
title LineageOS (Android 15 Go)
version $version
sort-key lineage
linux /$token/$version/linux
initrd /$token/$version/initrd
devicetree /$token/$version/s8003-n69.dtb
options root=PARTUUID=$uuid n69.dir=/android firmware_class.path=/vendor/firmware androidboot.hardware=n69 androidboot.selinux=permissive androidboot.usbcontroller=20c100000.usbdev log_buf_len=4M androidboot.boot_devices=none androidboot.verifiedbootstate=orange
architecture arm64
X
sync; mv "$entry.tmp" "$entry"; sync
echo "Start it with: orchard launch --entry $id"
