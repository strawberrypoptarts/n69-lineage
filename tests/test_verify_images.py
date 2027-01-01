import importlib.util
from pathlib import Path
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


if __name__ == '__main__':
    unittest.main()
