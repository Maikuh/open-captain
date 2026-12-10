"""Check the address range and block headers of an RP2040 UF2."""

import argparse
import struct
import sys
from pathlib import Path


UF2_BLOCK_SIZE = 512
UF2_PAYLOAD_SIZE = 256
UF2_HEADER = struct.Struct("<8I")
UF2_START_MAGIC = (0x0A324655, 0x9E5D5157)
UF2_END_MAGIC = 0x0AB16F30
UF2_FAMILY_ID_PRESENT = 0x2000
RP2040_FAMILY_ID = 0xE48BFF56
FLASH_START = 0x10000000
JOURNAL_START = 0x1007C000  # firmware/flash_disk.c: write journal, page history, then the setup volume
SRAM_START = 0x20000000
SRAM_END = 0x20042000  # Exclusive end of RP2040 SRAM.


def verify(path, ram=False):
    data = path.read_bytes()
    block_count, leftover = divmod(len(data), UF2_BLOCK_SIZE)
    if leftover or not block_count:
        raise ValueError(f"{path}: expected complete 512-byte UF2 blocks")

    start, limit = (SRAM_START, SRAM_END) if ram else (FLASH_START, JOURNAL_START)
    end = start + block_count * UF2_PAYLOAD_SIZE
    if end > limit:
        region = "RP2040 SRAM" if ram else "the flash range before the write journal"
        raise ValueError(f"{path}: UF2 extends outside {region} at {limit:#010x}")

    for index in range(block_count):
        offset = index * UF2_BLOCK_SIZE
        address = start + index * UF2_PAYLOAD_SIZE
        expected = (*UF2_START_MAGIC, UF2_FAMILY_ID_PRESENT, address,
                    UF2_PAYLOAD_SIZE, index, block_count, RP2040_FAMILY_ID)
        end_magic, = struct.unpack_from("<I", data, offset + UF2_BLOCK_SIZE - 4)
        if UF2_HEADER.unpack_from(data, offset) != expected or end_magic != UF2_END_MAGIC:
            raise ValueError(f"{path}: invalid RP2040 UF2 block {index}, expected address {address:#010x}")

    print(f"{path.name}: verified {block_count} blocks at {start:#010x}–{end - 1:#010x}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ram", action="store_true", help="Require an SRAM-only image")
    parser.add_argument("uf2", type=Path)
    args = parser.parse_args()
    try:
        verify(args.uf2, ram=args.ram)
    except (OSError, ValueError) as error:
        sys.exit(str(error))
