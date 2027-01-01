"""image/finish.sh against a stand-in for the phone's root. ORCHARD_BOOT_ENTRIES names Orchard's
boot-entries (in their install-tools.tar.gz); without it only the refusals are tested."""
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tarfile
import tempfile
import unittest

HERE = Path(__file__).resolve().parent.parent
SCRIPT = os.environ.get('ORCHARD_BOOT_ENTRIES')
SHELL = os.environ.get('FINISH_SHELL', 'sh').split()
UUID, OLD, IOS = '1a2b3c4d-0000-4000-8000-000000000001', '99999999-0000-4000-8000-000000000002', 'AAAAAAAA-0000-4000-8000-000000000003'
ADB_KEY = 'AAAAC3NzaC1lZDI1NTE5AAAAITestKeyOnly tomato@Tomatos-MacBook-Neo'


class Finish(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = r = Path(self.tmp.name)
        for d in ('android', 'run/orchard', 'boot/loader/entries', 'boot/old', 'boot/ios', 'usr/lib/modules/22.2/dtb', 'etc'):
            (r / d).mkdir(parents=True)
        for f in ('android/system.img', 'android/vendor.img', 'usr/lib/modules/22.2/vmlinuz',
                  'usr/lib/modules/22.2/initrd', 'usr/lib/modules/22.2/dtb/s8003-n69.dtb', 'boot/old/linux',
                  'boot/ios/linux', 'run/orchard/layer.tar.gz'):
            (r / f).write_bytes(f.encode())
        for name, uuid in (('old', OLD), ('ios', IOS.lower())):
            (r / f'boot/loader/entries/{name}.conf').write_text(f'title {name}\nlinux /{name}/linux\noptions root=PARTUUID={uuid} rw\n')
        self.firmware = self.bundle({'mixin.json': b'{"private": ["lib/firmware/apple/cal.bin"], "n": {}}',
                                     'lib/firmware/apple/cal.bin': b'secret', 'lib/firmware/brcm/wifi.bin': b'wifi'})

    def tearDown(self):
        self.tmp.cleanup()

    def bundle(self, files):
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode='w:gz') as t:
            for name, content in files.items():
                info = tarfile.TarInfo(name)
                info.size = len(content)
                t.addfile(info, io.BytesIO(content))
        return data.getvalue()

    def finish(self, indent=None, key=True, **change):
        r = self.root
        (r / 'run/orchard/firmware.tar.gz').write_bytes(self.firmware)
        plan = {'image': {'bytes': 5, 'map': {'format': 1, 'ranges': [[0, 5], [9, 1]]}},
                'root': {'partuuid': UUID}, 'boot': {'partuuid': IOS}, 'present': [IOS], 'account': None,
                'finish': 'own', 'layer': {'path': '/run/orchard/layer.tar.gz'},
                'firmware': {'path': '/run/orchard/firmware.tar.gz', 'bytes': len(self.firmware),
                             'sha256': hashlib.sha256(self.firmware).hexdigest()},
                'entry': {'id': 'android', 'title': 'Android "12L"', 'options': 'n69.dir=/android a=1', 'devicetree': 's8003-n69.dtb'}}
        if key:
            plan['usb_debugging'] = {'key': ADB_KEY}
        for k, value in change.items():
            plan[k] = {**plan[k], **value}
        (r / 'run/orchard/plan.json').write_text(json.dumps(plan, indent=indent))
        done = subprocess.run([*SHELL, str(HERE / 'image/finish.sh'), str(r / 'run/orchard/plan.json')],
                              env={**os.environ, 'ROOT': str(r)}, capture_output=True, text=True)
        self.log = done.stderr
        return done.returncode, [json.loads(line) for line in done.stdout.splitlines()]

    @unittest.skipUnless(SCRIPT, 'ORCHARD_BOOT_ENTRIES is not set')
    def test_android_gets_firmware_and_the_default_entry(self):
        r = self.root
        shutil.copy(SCRIPT, r / 'run/orchard/boot-entries')
        code, events = self.finish()
        self.assertEqual(code, 0, (events, self.log))
        self.assertEqual([e.get('step') for e in events],
                         ['firmware', 'remove-old-entries', 'platform-layer', 'boot-entry', 'boot-default', None])
        self.assertEqual(events[-1], {'event': 'finished'})
        self.assertEqual(events[3]['entry'], 'android-1a2b3c4d-22.2.conf')
        entry = (r / 'boot/loader/entries/android-1a2b3c4d-22.2.conf').read_text()
        self.assertIn('title Android "12L"\n', entry)
        self.assertIn(f'options root=PARTUUID={UUID} rw n69.dir=/android a=1', entry)
        self.assertEqual((r / 'boot/android-1a2b3c4d/22.2/linux').read_bytes(), b'usr/lib/modules/22.2/vmlinuz')
        self.assertIn('default android-1a2b3c4d-*', (r / 'boot/loader/loader.conf').read_text())
        cal, wifi = r / 'usr/lib/firmware/apple/cal.bin', r / 'usr/lib/firmware/brcm/wifi.bin'
        self.assertEqual((cal.read_bytes(), cal.stat().st_mode & 0o777, wifi.stat().st_mode & 0o777), (b'secret', 0o600, 0o644))
        # The computer's adb key, where Android keeps the keys it trusts (its /data is /android/data)
        key = r / 'android/data/misc/adb/adb_keys'
        self.assertEqual((key.read_text(), key.stat().st_mode & 0o777), (ADB_KEY + '\n', 0o600))
        # The phone's firmware also goes in as an extra initrd part (boot-entries names it after
        # the kernel's own initrd), for drivers that ask before /vendor/firmware is mounted
        part = r / 'etc/orchard/initrd.d/50-firmware.cpio'
        data = part.read_bytes()
        self.assertIn(b'lib/firmware/apple/cal.bin', data)
        self.assertIn(b'lib/firmware/brcm/wifi.bin', data)
        # Parse the actual newc headers. Merely finding filenames in the byte
        # stream misses the missing-parent failure of the kernel unpacker.
        offset = 0
        directories = set()
        files = set()
        while True:
            self.assertEqual(data[offset:offset + 6], b'070701')
            fields = [int(data[offset + 6 + i * 8:offset + 14 + i * 8], 16)
                      for i in range(13)]
            mode, size, namesize = fields[1], fields[6], fields[11]
            name = data[offset + 110:offset + 110 + namesize - 1].decode()
            if name == 'TRAILER!!!':
                break
            parent = str(Path(name).parent)
            self.assertTrue(parent == '.' or parent in directories, name)
            if stat.S_ISDIR(mode):
                directories.add(name)
            else:
                self.assertTrue(stat.S_ISREG(mode), name)
                files.add(name)
            offset = ((offset + 110 + namesize + 3) & ~3) + ((size + 3) & ~3)
        self.assertTrue({'lib', 'lib/firmware', 'lib/firmware/apple',
                         'lib/firmware/brcm'} <= directories)
        self.assertIn('lib/firmware/apple/cal.bin', files)
        self.assertIn('initrd /android-1a2b3c4d/22.2/initrd.d/50-firmware.cpio\n', entry)
        self.assertEqual((r / 'boot/android-1a2b3c4d/22.2/initrd.d/50-firmware.cpio').read_bytes().lstrip(b'\0'), data)
        self.assertEqual((r / 'boot/android-1a2b3c4d/22.2/initrd').read_bytes(), b'usr/lib/modules/22.2/initrd')
        # The replaced system's files go; those of a partition that stays do not
        self.assertFalse((r / 'boot/loader/entries/old.conf').exists() or (r / 'boot/old').exists())
        self.assertTrue((r / 'boot/loader/entries/ios.conf').exists() and (r / 'boot/ios/linux').exists())

    @unittest.skipUnless(SCRIPT, 'ORCHARD_BOOT_ENTRIES is not set')
    def test_without_usb_debugging_in_the_plan_no_key_is_written(self):
        r = self.root
        shutil.copy(SCRIPT, r / 'run/orchard/boot-entries')
        code, events = self.finish(key=False)
        self.assertEqual(code, 0, (events, self.log))
        self.assertFalse((r / 'android/data/misc/adb/adb_keys').exists())
        self.assertIn(b'lib/firmware/brcm/wifi.bin', (r / 'etc/orchard/initrd.d/50-firmware.cpio').read_bytes())

    def refused(self, code, **change):
        status, events = self.finish(**change)
        self.assertEqual((status, events[-1]['event'], events[-1]['code']), (1, 'error', code), self.log)
        self.assertFalse(list((self.root / 'boot/loader/entries').glob('android*')))

    def test_an_image_for_another_device_is_refused(self):
        self.refused('wrong-device', entry={'devicetree': 'x-n42.dtb'})

    def test_damaged_firmware_is_refused(self):
        self.refused('firmware-mismatch', firmware={'sha256': '0' * 64})

    def test_firmware_can_not_write_elsewhere(self):
        for name in ('etc/passwd', 'lib/firmware/../../etc/passwd'):
            self.firmware = self.bundle({name: b'x'})
            self.refused('unsafe-archive')

    def test_a_plan_spread_over_lines_reads_too(self):
        self.refused('wrong-device', indent=1, entry={'devicetree': 'x-n42.dtb'})


if __name__ == '__main__':
    unittest.main()
