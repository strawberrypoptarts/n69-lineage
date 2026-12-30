#!/usr/bin/env bash
# make-payload.sh KERNEL_DIR FIRMWARE_DIR M1N1 [ROOT]: runs on your computer, not in CI.
# KERNEL_DIR    the files of the release stage-kernel (Image.gz, n69.dtb, initramfs.cpio)
# FIRMWARE_DIR  a copy of the phone's /lib/firmware, with apple/ and brcm/
# M1N1          the m1n1 that starts Linux on this phone today
# ROOT          the Linux partition: a device or PARTUUID=... (default /dev/nvme0n1p4)
# Puts your firmware beside the first stage and prints the command that starts it.
set -euo pipefail
(( $# >= 3 )) || { sed -n '2,7s/^# //p' "$0"; exit 2; }
k=$(cd "$1" && pwd); fw=$(cd "$2" && pwd); m1n1=$3; root=${4:-/dev/nvme0n1p4}
for f in "$k"/{Image.gz,n69.dtb,initramfs.cpio} "$m1n1" "$fw"/apple/aop-s8000.bin "$fw"/apple/n69-fwstart.z2fw; do
  [[ -f $f ]] || { echo "missing: $f"; exit 1; }
done
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
mkdir -p "$t/lib/firmware"
for d in apple brcm; do [[ ! -d $fw/$d ]] || cp -RL "$fw/$d" "$t/lib/firmware/"; done
# The kernel unpacks archives one after the other
{ cat "$k/initramfs.cpio"; (cd "$t" && find lib | LC_ALL=C sort | cpio -o -H newc -R 0:0 2>/dev/null); } > "$k/payload.cpio"
args="androidboot.hardware=n69 androidboot.selinux=permissive androidboot.usbcontroller=20c100000.usbdev log_buf_len=4M"
args+=" androidboot.boot_devices=none androidboot.verifiedbootstate=orange root=$root firmware_class.path=/vendor/firmware"
echo "orchard run --device n69 --wait 120 --kernel '$k/Image.gz' --dtb '$k/n69.dtb' --initramfs '$k/payload.cpio' --m1n1 '$m1n1' --bootargs '$args'"
