"""Reject inconsistent GardenDroid product inputs before syncing Android."""
from pathlib import Path
import os
import re
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]


def target(ram):
    if type(ram) is int:
        if ram >= 4096:
            return "22.2", "15", False
        if 2048 <= ram <= 3072:
            return "22.2", "15", True
        if ram == 1024:
            return "19.1", "12L", False
        if ram == 512:
            return "15.1", "8.1", False
    raise ValueError(f"Unknown or unsupported physical RAM in MiB: {ram!r}")


def check(board):
    if not re.fullmatch(r"[a-z0-9_-]+", board):
        raise ValueError("Invalid board")
    folder = ROOT / "devices" / board
    port = tomllib.loads((folder / "port.toml").read_text())
    version, android, go = target(port.get("ram_mib"))
    if (port["board"], port["system"], port["version"], port["android"]) != (board, "LineageOS", version, android):
        raise ValueError(f"{board} requires LineageOS {version} and Android {android}")
    branches = re.findall(r"^LINEAGE_BRANCH=(.*)$", (ROOT / "versions.env").read_text(), re.M)
    if branches != ["lineage-" + version] or os.getenv("LINEAGE_BRANCH", branches[0]) != branches[0]:
        raise ValueError(f"{board} requires lineage-{version}")
    product = ROOT / "device/apple" / board / f"lineage_{board}.mk"
    text = re.sub(r"#.*", "", product.read_text())
    flags = (
        bool(re.search(r"^\s*PRODUCT_TYPE\s*:?=\s*go\b", text, re.M)),
        bool(re.search(r"^\s*PRODUCT_IS_GO\s*:?=\s*true\b", text, re.M)),
        "common_mini_go_phone.mk" in text,
    )
    if (go and not all(flags)) or (not go and (any(flags) or "go_defaults" in text)):
        raise ValueError(f"{product.name} requires Go={go}")
    print(f"{board}: {port['ram_mib']} MiB, LineageOS {version}, Android {android}" + (" Go" if go else ""))


if __name__ == "__main__":
    check(sys.argv[1])
