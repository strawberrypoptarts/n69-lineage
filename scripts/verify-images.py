#!/usr/bin/env python3
"""Check the built Android images before they are published.

    scripts/verify-images.py [--soong-variables FILE] system.img vendor.img

Checks the things the 16 KB n69 kernel needs and that regressed once already:
  * the images are clean ext4 filesystems;
  * libc.so (in the com.android.runtime APEX on the system image) uses Scudo, not jemalloc
    (jemalloc in Android 15 aborts on a 16 KB page kernel: "Unsupported system page size");
  * arm64-only zygote, dex2oat64, and the Apple ADBE Minigbm backend are present;
  * the native executables and libraries sampled from both images have every PT_LOAD
    segment aligned to at least 16 KB;
  * when --soong-variables is given (out/soong/soong.<product>.variables on CI,
    e.g. out/soong/soong.lineage_n69.variables), the build really had
    Malloc_low_memory=false, DeviceMaxPageSizeSupported="16384" and
    DeviceNoBionicPageSizeMacro=true; TargetBoots16K is checked in the matching
    .extra.variables file beside it.

Only reads the image files; no root, no mount, no loop device needed.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

PAGE = 16384
E2 = ['/opt/homebrew/opt/e2fsprogs/sbin', '/usr/local/opt/e2fsprogs/sbin']


def tool(name, env):
    path = os.environ.get(env) or shutil.which(name)
    if path:
        return path
    for folder in E2:
        candidate = Path(folder) / name
        if candidate.exists():
            return str(candidate)
    sys.exit(f'{name} is missing: install e2fsprogs')


class Images:
    def __init__(self, work):
        self.work = Path(work)
        self.debugfs = tool('debugfs', 'DEBUGFS')
        self.counter = 0

    def dump(self, image, path, name=None):
        """Extract PATH from the ext4 IMAGE to a file under work; returns its path."""
        self.counter += 1
        out = self.work / (name or f'{self.counter}-{Path(path).name}')
        out.unlink(missing_ok=True)
        done = subprocess.run([self.debugfs, '-R', f'dump {path} {out}', str(image)],
                              capture_output=True, text=True)
        if done.returncode or not out.exists() or out.stat().st_size == 0:
            raise AssertionError(f'{image}: cannot read {path} from the image: {done.stderr.strip()}')
        return out

    def read(self, image, path):
        self.counter += 1
        # debugfs has no stdout cat that is clean enough for binary files; dump and read
        return self.dump(image, path).read_bytes()


def elf_loads(data):
    """(e_machine, [p_align of every PT_LOAD]) or raises."""
    if data[:4] != b'\x7fELF' or data[4] != 2 or data[5] != 1:
        raise AssertionError('not a little-endian ELF64 file')
    machine = struct.unpack_from('<H', data, 18)[0]
    phoff = struct.unpack_from('<Q', data, 32)[0]
    phentsize, phnum = struct.unpack_from('<HH', data, 54)
    aligns = []
    for i in range(phnum):
        at = phoff + i * phentsize
        p_type, _flags, _off, _vaddr, _paddr, _filesz, _memsz, p_align = struct.unpack_from('<IIQQQQQQ', data, at)
        if p_type == 1:  # PT_LOAD
            if _off % PAGE != _vaddr % PAGE:
                raise AssertionError('PT_LOAD file offset and virtual address are not congruent modulo 16 KB')
            aligns.append(p_align)
    if not aligns:
        raise AssertionError('no PT_LOAD segments')
    return machine, aligns


def check_elf(label, data):
    try:
        machine, aligns = elf_loads(data)
    except (AssertionError, struct.error) as e:
        raise AssertionError(f'{label}: not a valid AArch64 ELF: {e}')
    if machine != 183:
        raise AssertionError(f'{label}: ELF machine {machine}, not AArch64 (183)')
    bad = [f'0x{a:x}' for a in aligns if a < PAGE or a % PAGE]
    if bad:
        raise AssertionError(f'{label}: PT_LOAD alignment {", ".join(bad)} is smaller than 16 KB (0x4000)')
    print(f'  {label}: AArch64, {len(aligns)} PT_LOAD segments, all aligned >= 0x4000')


def check_libc(images, system, work):
    apexes = []
    # The runtime APEX is named com.android.runtime.apex on Android 15; list its folder
    # only if the direct name is missing, so a renamed APEX is still found.
    try:
        apex = images.dump(system, '/system/apex/com.android.runtime.apex', 'com.android.runtime.apex')
    except AssertionError:
        listing = subprocess.run([images.debugfs, '-R', 'ls -l /system/apex', str(system)],
                                 capture_output=True, text=True)
        if listing.returncode:
            raise AssertionError(f'cannot list /system/apex: {listing.stderr.strip()}')
        names = [line.split()[-1] for line in listing.stdout.splitlines() if 'runtime' in line and '.apex' in line]
        if not names:
            raise AssertionError('/system/apex has no runtime APEX')
        apex = images.dump(system, f'/system/apex/{names[0]}', names[0])
    payload = work / 'apex_payload.img'
    with zipfile.ZipFile(apex) as z:
        payload.write_bytes(z.read('apex_payload.img'))
    libc = images.dump(payload, '/lib64/bionic/libc.so', 'libc.so')
    data = libc.read_bytes()

    check_elf('libc.so', data)
    needed = [b'Scudo ERROR:']
    forbidden = [b'<jemalloc>', b'je_malloc', b'Unsupported system page size']
    missing = [s.decode() for s in needed if s not in data]
    present = [s.decode() for s in forbidden if s in data]
    if missing:
        raise AssertionError(f'libc.so does not look like Scudo: missing {missing}')
    if present:
        raise AssertionError(f'libc.so still holds jemalloc ({present}): libc is built with the low-memory allocator')
    # The allocator is statically linked into libc.so; no Scudo symbols are exported, so
    # report the strings that identify it.
    print('  libc.so: Scudo allocator present, jemalloc absent')


def image_props(data):
    props = {}
    for line in data.decode().splitlines():
        line = line.strip()
        if not line or line.startswith('#') or '=' not in line:
            continue
        name, value = line.split('=', 1)
        if name in props and props[name] != value:
            raise AssertionError(f'conflicting property {name}: {props[name]!r} vs {value!r}')
        props[name] = value
    return props


def check_boot_props(props):
    expected = {
        'ro.zygote': 'zygote64',
        'dalvik.vm.dex2oat64.enabled': 'true',
        'ro.vendor.product.cpu.abilist': 'arm64-v8a',
        'ro.vendor.product.cpu.abilist32': '',
    }
    for key, want in expected.items():
        if props.get(key) != want:
            raise AssertionError(f'vendor build.prop: {key}={props.get(key)!r}; expected {want!r}')


def check_boot_userspace(images, system, vendor, work):
    # core_64_bit_only.mk must supply these, not just TARGET_ARCH in BoardConfig.
    check_boot_props(image_props(images.read(vendor, '/build.prop')))
    script = images.read(system, '/system/etc/init/hw/init.zygote64.rc')
    if b'app_process64' not in script:
        raise AssertionError('init.zygote64.rc does not launch app_process64')
    check_elf('app_process64', images.read(system, '/system/bin/app_process64'))

    # ART is a compressed APEX on this product, but accept the uncompressed form too.
    try:
        apex = images.dump(system, '/system/apex/com.android.art.apex', 'art.apex')
    except AssertionError:
        capex = images.dump(system, '/system/apex/com.android.art.capex', 'art.capex')
        with zipfile.ZipFile(capex) as archive:
            apex = work / 'art.apex'
            apex.write_bytes(archive.read('original_apex'))
    payload = work / 'art_payload.img'
    with zipfile.ZipFile(apex) as archive:
        with archive.open('apex_payload.img') as src, payload.open('wb') as dst:
            shutil.copyfileobj(src, dst)
    check_elf('ART dex2oat64', images.read(payload, '/bin/dex2oat64'))
    print('  arm64-only zygote, dex2oat64 enabled, and ART compiler present')

    # The A9 kernel reports DRM driver name "adbe". Ensure both the allocator
    # and mapper have the dedicated backend, with the RGBA client-target setting.
    props = image_props(images.read(system, '/system/build.prop'))
    if props.get('ro.surface_flinger.default_composition_pixel_format') != '1':
        raise AssertionError('system build.prop: SwiftShader needs RGBA8888 client targets (format 1)')
    gralloc = images.read(vendor, '/lib64/libminigbm_gralloc.so')
    check_elf('minigbm gralloc', gralloc)
    if b'backend_adbe\0' not in gralloc:
        raise AssertionError('libminigbm_gralloc.so is missing the ADBE DRM backend')
    print('  Minigbm: backend_adbe present (real allocation still requires hardware testing)')


def check_samples(images, system, vendor, work):
    system_files = [
        '/system/bin/init',
        '/system/bin/bootstrap/linker64',
        '/system/bin/servicemanager',
        '/system/bin/surfaceflinger',
        '/system/lib64/libbase.so',
        '/system/lib64/libc++.so',
        '/system/lib64/libutils.so',
        '/system/lib64/libandroid_runtime.so',
    ]
    vendor_files = [
        '/bin/hw/android.hardware.audio.service',
        '/bin/hw/android.hardware.light-service.n69',
        '/bin/hw/android.hardware.wifi-service',
        '/bin/hw/android.hardware.graphics.composer@2.1-service.drmfb',
        '/bin/hw/android.hardware.graphics.allocator-service.minigbm',
        '/bin/hw/android.hardware.sensors@1.0-service',
    ]
    checked = 0
    for image, files in ((system, system_files), (vendor, vendor_files)):
        for path in files:
            try:
                data = images.read(image, path)
            except AssertionError as e:
                if image == vendor or path.startswith('/system/bin/') or path.startswith('/system/lib64/libbase'):
                    raise
                print(f'  (skipping optional {path}: {e})')
                continue
            check_elf(f'{Path(image).name}:{path}', data)
            checked += 1
    if checked < 8:
        raise AssertionError(f'only {checked} ELF files were checked; expected the system and vendor samples')


def soong_extra_path(path):
    """soong.<product>.variables -> soong.<product>.extra.variables (soong.variables -> soong.extra.variables)."""
    path = Path(path)
    stem = path.name[:-len('.variables')] if path.name.endswith('.variables') else path.name
    return path.with_name(stem + '.extra.variables')


def check_soong(path):
    path = Path(path)
    data = json.loads(path.read_text())
    expect = {
        'Malloc_low_memory': False,
        'DeviceNoBionicPageSizeMacro': True,
        'DeviceMaxPageSizeSupported': '16384',
    }
    for key, want in expect.items():
        if key not in data:
            raise AssertionError(f'{path}: missing {key}')
        if data[key] != want:
            raise AssertionError(f'{path}: {key} is {data[key]!r}, expected {want!r}')
    print(f'  soong config: Malloc_low_memory=false, DeviceMaxPageSizeSupported=16384, DeviceNoBionicPageSizeMacro=true')
    # TargetBoots16K lives in the matching product-specific extra variables file
    # (out/soong/soong.lineage_n69.extra.variables from soong_extra_config.mk), beside it.
    extra = soong_extra_path(path)
    if not extra.is_file():
        raise AssertionError(f'{path}: matching extra variables file {extra} is missing')
    var = json.loads(extra.read_text()).get('TargetBoots16K')
    if var is not True:
        raise AssertionError(f'{extra}: TargetBoots16K is {var!r}, expected true')
    print(f'  soong config ({extra.name}): TargetBoots16K=true')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--soong-variables', type=Path)
    ap.add_argument('system', type=Path)
    ap.add_argument('vendor', type=Path)
    a = ap.parse_args()
    for image in (a.system, a.vendor):
        if not image.is_file() or image.stat().st_size == 0:
            sys.exit(f'{image}: not an image file')
    fsck = tool('e2fsck', 'E2FSCK')
    for image in (a.system, a.vendor):
        check = subprocess.run([fsck, '-fn', str(image)], capture_output=True, text=True)
        if check.returncode:
            raise AssertionError(f'{image}: e2fsck failed ({check.returncode})\n{check.stdout}\n{check.stderr}')
        print(f'  {image.name}: clean ext4 filesystem (read-only e2fsck)')
    with tempfile.TemporaryDirectory(prefix='verify-images-') as tmp:
        images = Images(tmp)
        print(f'Checking {a.system.name} and {a.vendor.name}')
        check_libc(images, a.system, Path(tmp))
        check_samples(images, a.system, a.vendor, Path(tmp))
        check_boot_userspace(images, a.system, a.vendor, Path(tmp))
        if a.soong_variables:
            check_soong(a.soong_variables)
    print('IMAGES VERIFIED')


if __name__ == '__main__':
    main()
