#!/bin/bash
# image-test.sh IMAGE_FOLDER INSTALL_TOOLS: the end of an own-finish install, as Orchard's install
# system does it on the device (docs/install-protocol.md, "A system that finishes itself"), on a
# loop device. Runs as root on Linux with qemu-user for aarch64.
set -euo pipefail
image=$1 tools=$2 w=$(mktemp -d); uuid=1a2b3c4d-0000-4000-8000-000000000001 old=99999999-0000-4000-8000-000000000002
adbkey='AAAAC3NzaC1lZDI1NTE5AAAAITestKeyOnly tomato@Tomatos-MacBook-Neo'
entry=$(tar tzf "$tools" | grep 'boot-entries$' | head -1)
[[ -n $entry ]] || { echo "install-tools.tar.gz holds no boot-entries" >&2; exit 1; }
tar xzf "$tools" -C "$w" "$entry"
python3 - "$image" "$w/disk" <<'P'
import json, subprocess, sys
m = json.load(open(sys.argv[1] + '/root.map.json'))
z = subprocess.Popen(['zstd', '-dc', '--long=27', sys.argv[1] + '/root.blocks.zst'], stdout=subprocess.PIPE)
with open(sys.argv[2], 'wb') as f:
    f.truncate(max(4 << 30, m["blocks"] * m["block_size"]))
    for first, count in m['ranges']:
        f.seek(first * m['block_size'])
        left = count * m['block_size']
        while left:
            b = z.stdout.read(min(left, 1 << 22))
            assert b, 'the image is too short'
            f.write(b); left -= len(b)
assert not z.stdout.read(1) and z.wait() == 0
P
tune2fs -U "$uuid" -L android "$w/disk" >/dev/null; resize2fs "$w/disk" >/dev/null 2>&1
truncate -s 64M "$w/fat"; mkfs.vfat "$w/fat" >/dev/null
mkdir "$w/run" "$w/fw" "$w/new"; n=$w/new
mount -o loop "$w/disk" "$n"
mount -t proc proc "$n/proc"; mount -t sysfs sysfs "$n/sys"; mount -t devtmpfs dev "$n/dev"
mount -t tmpfs -o mode=0755 tmpfs "$n/run"; mkdir -p "$n/run/orchard" "$n/boot"; mount --bind "$w/run" "$n/run/orchard"
mount -t vfat -o loop "$w/fat" "$n/boot"
cp "$n/etc/os-release" "$w/run/os-release"; cp "$w/$entry" "$w/run/boot-entries"
mkdir -p "$n/boot/loader/entries" "$n/boot/old/1"; echo x > "$n/boot/old/1/linux"
printf 'title old\nlinux /old/1/linux\noptions root=PARTUUID=%s rw\n' $old > "$n/boot/loader/entries/old.conf"
mkdir -p "$w/fw/lib/firmware/apple"; echo aop > "$w/fw/lib/firmware/apple/aop-s8000.bin"; echo own > "$w/fw/lib/firmware/apple/cal"
echo '{"private": ["lib/firmware/apple/cal"]}' > "$w/fw/mixin.json"
(cd "$w/fw" && tar czf "$w/run/firmware.tar.gz" mixin.json lib/firmware/apple/cal lib/firmware/apple/aop-s8000.bin)
echo layer > "$w/run/platform.tar.gz"   # the staged Orchard platform layer
python3 - "$w/run" "$image" "$uuid" "$adbkey" <<'P'
import hashlib, json, pathlib, sys, tomllib
run, image = map(pathlib.Path, sys.argv[1:3])
r, fw = tomllib.loads((image / 'release.toml').read_text()), (run / 'firmware.tar.gz').read_bytes()
# install_plan::entry: the release's name made a plain id
slug, dash = '', False
for c in r['name'].lower():
    if c.isalnum():
        slug += c; dash = False
    elif not dash:
        slug += '-'; dash = True
slug = slug.strip('-')
ranges = [[i * 9, 3] for i in range(9000)]   # a large map must not slow the phone down
(run / 'plan.json').write_text(json.dumps({'version': 2, 'finish': 'own', 'account': None,
    'usb_debugging': {'key': sys.argv[4]},
    'image': {'bytes': r['root']['bytes'], 'sha256': r['root']['sha256'], 'map': {'format': 1, 'ranges': ranges}},
    'root': {'partuuid': sys.argv[3]}, 'boot': {'partuuid': 'AAAAAAAA-0000-4000-8000-000000000003'},
    'present': ['AAAAAAAA-0000-4000-8000-000000000003'],
    'layer': {'path': '/run/orchard/platform.tar.gz'},
    'firmware': {'path': '/run/orchard/firmware.tar.gz', 'bytes': len(fw), 'sha256': hashlib.sha256(fw).hexdigest()},
    'entry': {'id': slug, 'title': r['name'], 'options': r['cmdline'] + ' fbcon=map:9 vt.global_cursor_default=0',
              'devicetree': pathlib.Path(next((run / '../new/usr/lib/modules').glob('*/dtb/*'))).name}}))
(run / 'slug').write_text(slug)
P
slug=$(cat "$w/run/slug")
time env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin chroot "$n" /usr/lib/orchard/finish /run/orchard/plan.json 2>"$w/log" | tee "$w/events" || { cat "$w/log"; exit 1; }
cat "$w/log"
tail -1 "$w/events" | grep -qx '{"event": "finished"}'
grep -q "\"step\": \"boot-entry\".*\"entry\": \"$slug-1a2b3c4d-22.2.conf\"" "$w/events"
cat "$n"/boot/loader/entries/*.conf "$n/boot/loader/loader.conf"; find "$n/boot" "$n/android" "$n/usr/lib/firmware" -type f -printf '%M %u %s %P\n'
[ ! -e "$n/boot/old" ] && [ ! -e "$n/boot/loader/entries/old.conf" ]
[ -f "$n/boot/loader/entries/$slug-1a2b3c4d-22.2.conf" ]
grep -qx "architecture aa64" "$n"/boot/loader/entries/$slug-1a2b3c4d-22.2.conf
grep -q "default $slug-1a2b3c4d-" "$n/boot/loader/loader.conf"
[ "$(stat -c '%u %a' "$n/usr/lib/firmware/apple/cal")" = '0 600' ]
[ "$(stat -c %a "$n/usr/lib/firmware/apple/aop-s8000.bin")" = 644 ]
# the firmware is also an extra initrd part the entry names, for the drivers that ask before /vendor
grep -q "initrd /$slug-1a2b3c4d/22.2/initrd.d/50-firmware.cpio" "$n"/boot/loader/entries/$slug-1a2b3c4d-22.2.conf
grep -aq 'lib/firmware/apple/aop-s8000.bin' "$n"/boot/$slug-1a2b3c4d/22.2/initrd.d/50-firmware.cpio
grep -qxF "$adbkey" "$n/android/data/misc/adb/adb_keys"
[ "$(stat -c '%u %a' "$n/android/data/misc/adb/adb_keys")" = '0 600' ]
[ ! -e "$w/run/platform.tar.gz" ]
[ -x "$n/usr/lib/orchard/finish" ]
! find "$n/android" "$n/usr" "$n/etc" ! -uid 0 | grep .
file "$n/android/system.img" "$n/android/vendor.img" | grep -v tmp || :; dumpe2fs -h "$n/android/system.img" >/dev/null 2>&1
chroot "$n" /usr/bin/busybox sh -n /usr/bin/init    # only read: a chroot could restart this computer
# the Android images inside the installer root are the ones scripts/verify-images.py accepts
python3 "$(cd "$(dirname "$0")/.." && pwd)/scripts/verify-images.py" "$n/android/system.img" "$n/android/vendor.img"
umount "$n/boot" "$n/run/orchard" "$n/run" "$n/dev" "$n/sys" "$n/proc" "$n"
e2fsck -fn "$w/disk"
echo "IMAGE TEST PASS"
