"""Check that the persistent RP2040 UF2 ends before the setup volume."""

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
SETUP_VOLUME_START = 0x10080000  # firmware/flash_disk.c


def verify(path):
    data = path.read_bytes()
    block_count, leftover = divmod(len(data), UF2_BLOCK_SIZE)
    if leftover or not block_count:
        raise ValueError(f"{path}: expected complete 512-byte UF2 blocks")

    end = FLASH_START + block_count * UF2_PAYLOAD_SIZE
    if end > SETUP_VOLUME_START:
        raise ValueError(f"{path}: UF2 overlaps the setup volume at {SETUP_VOLUME_START:#010x}")

    for index in range(block_count):
        offset = index * UF2_BLOCK_SIZE
        address = FLASH_START + index * UF2_PAYLOAD_SIZE
        expected = (*UF2_START_MAGIC, UF2_FAMILY_ID_PRESENT, address,
                    UF2_PAYLOAD_SIZE, index, block_count, RP2040_FAMILY_ID)
        end_magic, = struct.unpack_from("<I", data, offset + UF2_BLOCK_SIZE - 4)
        if UF2_HEADER.unpack_from(data, offset) != expected or end_magic != UF2_END_MAGIC:
            raise ValueError(f"{path}: invalid RP2040 UF2 block {index}, expected address {address:#010x}")

    print(f"{path.name}: verified {block_count} blocks at {FLASH_START:#010x}–{end - 1:#010x}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: verify-release-uf2.py PATH_TO_UF2")
    try:
        verify(Path(sys.argv[1]))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
