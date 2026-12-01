"""Builds the GitHub Pages site from a finished firmware build.

Usage: python flasher/make_site.py VERSION [OUTPUT_FOLDER]

The parts are kept separate on purpose. A single merged file would also overwrite
the saved WiFi, PIN and settings every time someone reflashes over USB. Filenames
include the version so a cached old file can't be paired with a new manifest.
"""
import json
import re
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "firmware" / ".pio" / "build" / "xiao_c3"
BOOT_APP0 = (Path.home() / ".platformio/packages/framework-arduinoespressif32"
             / "tools/partitions/boot_app0.bin")


def main():
    version = sys.argv[1]
    if not re.fullmatch(r"\d+\.\d+\.\d+(-\w+)?", version):
        sys.exit(f"Bad version: {version}")
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "_site"
    out.mkdir(parents=True, exist_ok=True)

    firmware = (BUILD / "firmware.bin").read_bytes()
    if version.encode() not in firmware:
        sys.exit(f"firmware.bin wasn't built as version {version}. Set FW_VERSION and rebuild.")

    parts = []
    for source, name, offset in [
        (BUILD / "bootloader.bin", "bootloader", 0x0),
        (BUILD / "partitions.bin", "partitions", 0x8000),
        (BOOT_APP0, "boot_app0", 0xE000),  # makes the board start the app we just flashed
        (BUILD / "firmware.bin", "laser-chiller", 0x10000),
    ]:
        filename = f"{name}-{version}.bin"
        shutil.copyfile(source, out / filename)
        parts.append({"path": filename, "offset": offset})

    manifest = {
        "name": "Laser Chiller",  # must match DEVICE_NAME in config.h
        "version": version,
        "new_install_prompt_erase": True,
        "new_install_improv_wait_time": 15,
        "builds": [{"chipFamily": "ESP32-C3", "improv": True, "parts": parts}],
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    shutil.copyfile(ROOT / "flasher" / "index.html", out / "index.html")
    print(f"Site for {version} written to {out}")


if __name__ == "__main__":
    main()
