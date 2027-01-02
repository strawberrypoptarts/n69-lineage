"""Exercise a new 1 GB board without changing a real port."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import unittest


class LowMemoryTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        script = Path(__file__).with_name("check-ram.py")
        self.script = self.root / "scripts/check-ram.py"
        self.script.parent.mkdir()
        self.script.write_bytes(script.read_bytes())
        folder = self.root / "devices/example"
        folder.mkdir(parents=True)
        (folder / "port.toml").write_text(
            'board="example"\nram_mib=1024\nsystem="LineageOS"\nversion="19.1"\nandroid="12L"\n'
        )
        (self.root / "versions.env").write_text("LINEAGE_BRANCH=lineage-19.1\n")
        self.product = self.root / "device/apple/example" / "lineage_example.mk"
        self.product.parent.mkdir(parents=True, exist_ok=True)
        self.defaults = "$(call inherit-product, $(SRC_TARGET_DIR)/product/go_defaults.mk)\n"
        self.base = "$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base.mk)\n"
        self.kind = "PRODUCT_TYPE := go\n"
        self.product.write_text(self.defaults + self.base + self.kind)
        self.prop = self.root / "out/system/build.prop"
        self.prop.parent.mkdir(parents=True)
        self.prop.write_text("ro.config.low_ram=true\n")

    def run_check(self):
        return subprocess.run(
            [sys.executable, self.script, "example", self.root / "out"],
            env=dict(os.environ, LINEAGE_BRANCH="lineage-19.1"), capture_output=True, text=True,
        )

    def test_new_board(self):
        result = self.run_check()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(result.stdout.rstrip().endswith("Android 12L"))

    def test_invalid_product(self):
        for content in (self.defaults, self.kind, self.base + self.defaults + self.kind,
                        self.defaults + self.kind + "PRODUCT_TYPE := normal\n"):
            with self.subTest(content=content):
                self.product.write_text(content)
                self.assertIn("requires go_defaults", self.run_check().stderr)

    def test_invalid_output(self):
        for value in ("", "false", "true\nro.config.low_ram=false"):
            with self.subTest(value=value):
                self.prop.write_text("ro.config.low_ram=" + value)
                self.assertIn("requires ro.config.low_ram=true", self.run_check().stderr)


if __name__ == "__main__":
    unittest.main()
