#!/bin/sh
# install.sh FILES: runs as root on the device, in the Linux Orchard installed there.
# FILES is an image `tuxidroid.py fetch` made. Adds Android beside that Linux: two disk images in
# /android and a boot entry of its own, as Orchard's docs/boot-contract.md describes. It deletes
# nothing, and leaves the partitions, iOS, the Linux and the default entry alone. Run again with a
# newer image, it replaces its own files and keeps Android's data.
set -eu
R=${ROOT:-}                      # only for tests
die() { echo "$*" >&2; exit 1; }
[ -r "$R/etc/orchard/boot-entry" ] || die "This is not a system Orchard installed."
opts=$(sed -n 's/^options=//p' "$R/etc/orchard/boot-entry")
case " $opts " in *' root=PARTUUID='*) ;; *) die "Its boot entry names no PARTUUID." ;; esac
uuid=${opts#*root=PARTUUID=}; uuid=${uuid%% *}
case $uuid in ''|*[!0-9a-fA-F-]*) die "Its PARTUUID looks wrong." ;; esac
from=${1:?usage: install.sh FILES}
[ -r "$from/image.conf" ] || die "missing: $from/image.conf"
get() { sed -n "s/^$1=//p" "$from/image.conf"; }
board=$(get board); version=$(get version)
# The device tree names the board, so an image for another device stops here
compatible=$(get compatible); [ -n "$compatible" ] || compatible="apple,${board}ap"
tr '\0' '\n' < "$R/proc/device-tree/compatible" | grep -qx "$compatible" || die "This image is for the $board, not for this device."
# unpack FILE NEW: leaves holes where there are only zeros. Orchard's Alpine has no zstd, but Python 3.14
if command -v zstd >/dev/null; then
    unpack() { zstd -dqf --sparse "$1" -o "$2"; }
elif python3 -c 'import compression.zstd' 2>/dev/null; then
    unpack() { python3 -c 'import sys
from compression import zstd
with zstd.open(sys.argv[1]) as i, open(sys.argv[2], "wb") as o:
    while b := i.read(1 << 20):
        o.write(b) if b.count(0) != len(b) else o.seek(len(b), 1)
    o.truncate()' "$1" "$2"; }
else
    die "This Linux can't unpack zstd files. Install zstd on it first."
fi
(cd "$from" && sha256sum -c SHA256SUMS >/dev/null) || die "The files are damaged."
get needs > "$from/needs"
while read -r f; do
    # shellcheck disable=SC2086
    ls "$R/"$f >/dev/null 2>&1 || die "Orchard's install lacks /$f"
done < "$from/needs"
free=$(df -Pk "$R/" | awk 'NR==2 {print int($4 / 1024)}')
[ "$free" -ge "$(get free_mib)" ] || die "Needs $(get free_mib) MiB free, there are $free."

# The phone's own firmware that built-in drivers ask for before /vendor is mounted (AOP,
# touch, Wi-Fi, Bluetooth), as a newc archive to append to the first stage's initrd: the
# kernel unpacks one archive after the other and looks in the initramfs's /lib/firmware when
# /vendor/firmware is not there yet.
firmware_cpio() {  # firmware_cpio OUT
    out=$1
    if command -v cpio >/dev/null; then
        {
            printf '%s\n' lib/firmware/apple/aop-s8000.bin lib/firmware/apple/aop-s8000-ext.bin \
                          lib/firmware/apple/n69-fwstart.z2fw
            [ ! -d "$R/lib/firmware/brcm" ] || find "$R/lib/firmware/brcm" -type f | sed "s|^$R/||"
        } | (cd "${R:-/}" && cpio -o -H newc --quiet) > "$out"
    elif command -v python3 >/dev/null; then
        python3 - "$R" "$out" <<'PY'
import os, stat, sys
root, out = sys.argv[1] or '/', sys.argv[2]
entries = []
for d in ('lib', 'lib/firmware', 'lib/firmware/apple'):
    entries.append((d, stat.S_IFDIR | 0o755, b''))
for name in ('lib/firmware/apple/aop-s8000.bin', 'lib/firmware/apple/aop-s8000-ext.bin',
             'lib/firmware/apple/n69-fwstart.z2fw'):
    path = os.path.join(root, name)
    if os.path.isfile(path):
        with open(path, 'rb') as f:
            entries.append((name, stat.S_IFREG | 0o644, f.read()))
brcm = os.path.join(root, 'lib/firmware/brcm')
if os.path.isdir(brcm):
    entries.append(('lib/firmware/brcm', stat.S_IFDIR | 0o755, b''))
    for d, dirs, files in sorted(os.walk(brcm)):
        rel = os.path.relpath(d, root).replace(os.sep, '/')
        for sd in sorted(dirs):
            entries.append((rel + '/' + sd, stat.S_IFDIR | 0o755, b''))
        for f in sorted(files):
            with open(os.path.join(d, f), 'rb') as fh:
                entries.append((rel + '/' + f, stat.S_IFREG | 0o644, fh.read()))
with open(out, 'wb') as o:
    def put(name, mode, data, ino):
        nb = name.encode() + b'\0'
        fields = (ino, mode, 0, 0, 2 if stat.S_ISDIR(mode) else 1, 0, len(data), 0, 0, 0, 0, len(nb), 0)
        o.write(b'070701' + b''.join(b'%08x' % v for v in fields))
        o.write(nb + b'\0' * (-(110 + len(nb)) % 4))
        o.write(data + b'\0' * (-len(data) % 4))
    for i, (name, mode, data) in enumerate(entries, 1):
        put(name, mode, data, i)
    put('TRAILER!!!', 0, b'', 0)
PY
    else
        die "This Linux has neither cpio nor python3 to pack the firmware for the first stage."
    fi
}

token=tuxidroid-${uuid%%-*}; id=$token-$version
entries=$R/boot/loader/entries; files=$R/boot/$token/$version; android=$R/android
mkdir -p "$android" "$files" "$entries"
for i in system vendor; do
    echo "Writing $i (slow, leave the device plugged in)"
    unpack "$from/$i.img.zst" "$android/$i.img.new"
done
cp "$from/$(get kernel)" "$files/linux.new"
cp "$from/$(get dtb)" "$files/board.dtb.new"
echo "Packing firmware into the first stage"
firmware_cpio "$files/firmware.cpio.tmp"
cat "$from/$(get initramfs)" "$files/firmware.cpio.tmp" > "$files/initrd.new"
rm -f "$files/firmware.cpio.tmp"
cat > "$entries/$id.conf.new" <<X
title $(get title)
version $version
sort-key tuxidroid
linux /$token/$version/linux
initrd /$token/$version/initrd
devicetree /$token/$version/board.dtb
options root=PARTUUID=$uuid $(get options)
architecture $(get architecture)
X
# Everything is on the device: only now do the new files take their places, the entry last
sync
for f in "$android/system.img" "$android/vendor.img" "$files/linux" "$files/board.dtb" "$files/initrd"; do mv "$f.new" "$f"; done
echo "$id" > "$android/entry"
sync; mv "$entries/$id.conf.new" "$entries/$id.conf"; sync
echo "ENTRY $id"
