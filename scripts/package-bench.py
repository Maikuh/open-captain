"""Verify the RP2040 build outputs and package the bench files."""

import hashlib
from pathlib import Path
import struct
import sys
from zipfile import ZIP_DEFLATED, ZipFile


UF2_BLOCK_SIZE = 512
UF2_PAYLOAD_SIZE = 256
UF2_HEADER = struct.Struct("<8I")
UF2_START_MAGIC = (0x0A324655, 0x9E5D5157)
UF2_END_MAGIC = 0x0AB16F30
UF2_FAMILY_ID_PRESENT = 0x2000
RP2040_FAMILY_ID = 0xE48BFF56


def read_verified_uf2(path, start, limit):
    data = path.read_bytes()
    block_count, leftover = divmod(len(data), UF2_BLOCK_SIZE)
    if leftover or not block_count:
        raise ValueError(f"{path}: expected complete 512-byte UF2 blocks")

    end = start + block_count * UF2_PAYLOAD_SIZE
    if end > limit:
        raise ValueError(f"{path}: UF2 would extend past {limit:#010x}")

    for index in range(block_count):
        offset = index * UF2_BLOCK_SIZE
        address = start + index * UF2_PAYLOAD_SIZE
        expected = (*UF2_START_MAGIC, UF2_FAMILY_ID_PRESENT, address,
                    UF2_PAYLOAD_SIZE, index, block_count, RP2040_FAMILY_ID)
        end_magic, = struct.unpack_from("<I", data, offset + UF2_BLOCK_SIZE - 4)
        if UF2_HEADER.unpack_from(data, offset) != expected or end_magic != UF2_END_MAGIC:
            raise ValueError(f"{path}: invalid RP2040 UF2 block {index}, expected address {address:#010x}")

    print(f"{path.name}: verified {block_count} blocks at {start:#010x}–{end - 1:#010x}")
    return data


def package(root, build, sdk):
    # The persistent setup volume begins at 0x10080000 in firmware/flash_disk.c.
    # The RAM trial is confined to the RP2040 SRAM address range.
    images = {
        "firmware/open_captain.uf2": read_verified_uf2(
            build / "rp2040/firmware/open_captain.uf2", 0x10000000, 0x10080000),
        "firmware/open_captain_ram_trial.uf2": read_verified_uf2(
            build / "ram/firmware/open_captain_ram_trial.uf2", 0x20000000, 0x20042000),
    }
    files = [root / name for name in ("README.md", "LICENSE", "ROADMAP.md", "TODO.md")]
    files.extend(sorted((root / "docs").glob("*.md")))
    files.extend(sorted((root / "examples").rglob("*.txt")))
    files.append(root / "editor/validator-notices.txt")
    for pattern in ("*.html", "*.css", "*.js"):
        files.extend(sorted((root / "editor").glob(pattern)))

    firmware_notices = {
        "pico-sdk.txt": sdk / "LICENSE.TXT",
        "pico-printf.txt": sdk / "src/rp2_common/pico_printf/LICENSE",
        "tinyusb.txt": sdk / "lib/tinyusb/LICENSE",
        "fatfs.md": root / "third_party/fatfs/README.md",
    }
    for archive, include_firmware in (("open-captain-editor.zip", False), ("open-captain-bench.zip", True)):
        with ZipFile(build / archive, "w", ZIP_DEFLATED) as bundle:
            for path in files:
                bundle.write(path, path.relative_to(root))
            if include_firmware:
                for name, data in images.items():
                    bundle.writestr(name, data)
                for name, notice in firmware_notices.items():
                    bundle.write(notice, f"licenses/{name}")
                checksums = "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in images.items())
                bundle.writestr("SHA256SUMS.txt", checksums)
        print(f"Created {build / archive}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("Usage: package-bench.py BUILD_DIR PICO_SDK_PATH")
    try:
        package(Path(__file__).resolve().parents[1], Path(sys.argv[1]), Path(sys.argv[2]))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
