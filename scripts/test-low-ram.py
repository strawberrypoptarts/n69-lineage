"""Exercise 512 MB and 1 GB boards without changing a real port."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import unittest


class LowMemoryTest(unittest.TestCase):
    ram, version, android, label = 1024, "19.1", "12L", "12L"
    kind = "PRODUCT_TYPE := go\n"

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
            f'board="example"\nram_mib={self.ram}\nsystem="LineageOS"\n'
            f'version="{self.version}"\nandroid="{self.android}"\n'
        )
        (self.root / "versions.env").write_text(f"LINEAGE_BRANCH=lineage-{self.version}\n")
        self.product = self.root / "device/apple/example" / "lineage_example.mk"
        self.product.parent.mkdir(parents=True, exist_ok=True)
        self.defaults = "$(call inherit-product, $(SRC_TARGET_DIR)/product/go_defaults.mk)\n"
        self.base = "$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base.mk)\n"
        self.product.write_text(self.defaults + self.base + self.kind)
        self.prop = self.root / "out/system/build.prop"
        self.prop.parent.mkdir(parents=True)
        self.prop.write_text("ro.config.low_ram=true\n")

    def run_check(self):
        return subprocess.run(
            [sys.executable, self.script, "example", self.root / "out"],
            env=dict(os.environ, LINEAGE_BRANCH=f"lineage-{self.version}"), capture_output=True, text=True,
        )

    def test_new_board(self):
        result = self.run_check()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(result.stdout.rstrip().endswith(f"Android {self.label}"))

    def test_invalid_product(self):
        invalid = [self.base + self.kind, self.base + self.defaults + self.kind,
                   self.defaults + self.kind + "PRODUCT_TYPE := normal\n",
                   self.defaults + self.kind + "PRODUCT_IS_GO := true\n"]
        if self.kind:
            invalid.append(self.defaults + self.base)
        for content in invalid:
            with self.subTest(content=content):
                self.product.write_text(content)
                self.assertNotEqual(self.run_check().returncode, 0)

    def test_invalid_output(self):
        for value in ("", "false", "true\nro.config.low_ram=false"):
            with self.subTest(value=value):
                self.prop.write_text("ro.config.low_ram=" + value)
                self.assertIn("requires ro.config.low_ram=true", self.run_check().stderr)


class OreoTest(LowMemoryTest):
    ram, version, android, label = 512, "15.1", "8.1", "8.1 Oreo"
    kind = ""

    def test_wrong_branch(self):
        (self.root / "versions.env").write_text("LINEAGE_BRANCH=lineage-19.1\n")
        self.assertIn("requires lineage-15.1", self.run_check().stderr)


if __name__ == "__main__":
    unittest.main()
