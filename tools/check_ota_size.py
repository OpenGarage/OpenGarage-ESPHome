"""Check an ESP8266 OTA binary against the shared 4M/1M flash layout."""
from pathlib import Path
import argparse

SECTOR = 0x1000
FS_START = 0x300000
PAIRING_START = 0x1FE000
JOURNAL_END = 0x201000
# A peer firmware can occupy the full linked application slot.
PEER_SIZE = 0xFF000


def check_size(size):
    rounded = (size + SECTOR - 1) // SECTOR * SECTOR
    # Unknown-size OTA starts a sector above the running sketch. Budget for
    # both directions (peer -> ESPHome or ESPHome -> peer). Known-size OTA
    # stages below FS_START. None may touch HomeKit pairing or the journal.
    if (size <= 0 or PEER_SIZE + SECTOR + rounded > PAIRING_START
            or FS_START - max(rounded, PEER_SIZE) < JOURNAL_END):
        raise ValueError(f"OTA image of {size} bytes exceeds the supported flash layout")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    args = parser.parse_args()
    try:
        check_size(args.image.stat().st_size)
    except ValueError as error:
        parser.exit(1, f"{error}\n")
