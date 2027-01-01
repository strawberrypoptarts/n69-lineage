import importlib.util
from pathlib import Path
import struct
import unittest

spec = importlib.util.spec_from_file_location(
    'verify_images', Path(__file__).resolve().parents[1] / 'scripts/verify-images.py')
verify = importlib.util.module_from_spec(spec)
spec.loader.exec_module(verify)


class BootProperties(unittest.TestCase):
    def setUp(self):
        self.valid = {
            'ro.zygote': 'zygote64',
            'dalvik.vm.dex2oat64.enabled': 'true',
            'ro.vendor.product.cpu.abilist': 'arm64-v8a',
            'ro.vendor.product.cpu.abilist32': '',
        }

    def test_valid(self):
        verify.check_boot_props(self.valid)

    def test_rejects_old_zygote(self):
        self.valid['ro.zygote'] = 'zygote32'
        with self.assertRaisesRegex(AssertionError, 'ro.zygote'):
            verify.check_boot_props(self.valid)

    def test_rejects_missing_compiler_selection(self):
        del self.valid['dalvik.vm.dex2oat64.enabled']
        with self.assertRaisesRegex(AssertionError, 'dex2oat64'):
            verify.check_boot_props(self.valid)

    def test_conflicting_properties(self):
        with self.assertRaisesRegex(AssertionError, 'conflicting property'):
            verify.image_props(b'ro.zygote=zygote32\nro.zygote=zygote64\n')


class LoadSegments(unittest.TestCase):
    @staticmethod
    def elf(offset=0x4000, virtual=0x8000, align=0x4000):
        data = bytearray(120)
        data[:6] = b'\x7fELF\x02\x01'
        struct.pack_into('<H', data, 18, 183)
        struct.pack_into('<Q', data, 32, 64)
        struct.pack_into('<HH', data, 54, 56, 1)
        struct.pack_into('<IIQQQQQQ', data, 64, 1, 5, offset, virtual, virtual, 1, 1, align)
        return data

    def test_aligned(self):
        verify.check_elf('fixture', self.elf())

    def test_small_alignment(self):
        with self.assertRaisesRegex(AssertionError, 'alignment'):
            verify.check_elf('fixture', self.elf(align=0x1000))

    def test_misaligned_offset(self):
        with self.assertRaisesRegex(AssertionError, 'not congruent'):
            verify.check_elf('fixture', self.elf(offset=0x5000))


if __name__ == '__main__':
    unittest.main()
