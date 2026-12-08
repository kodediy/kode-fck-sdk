#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The SHA-256 of an ESP-IDF app image's content: what the C5 loads, without the 65 bytes that differ
from one machine's build to another's although the code does not - the ELF's SHA-256 the app's
description carries (esp_app_desc_t.app_elf_sha256, the ELF's debug information differs), and so the
image's checksum byte and the SHA-256 appended to it. firmware/README.md says why.

    usage: tools/c5_content.py <app.bin>     prints the hash; exit 1 if it is not an app image
"""
import hashlib
import struct
import sys

IMAGE_MAGIC = 0xE9
DESC_OFFSET = 0x20                 # after the image header (24) and the first segment's header (8)
DESC_MAGIC = 0xABCD5432
ELF_SHA_OFFSET = DESC_OFFSET + 0x90
HASH_APPENDED = 23                 # esp_image_header_t.hash_appended


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__.strip().splitlines()[-1].strip(), file=sys.stderr)
        return 2
    b = bytearray(open(sys.argv[1], "rb").read())
    if len(b) < ELF_SHA_OFFSET + 64 or b[0] != IMAGE_MAGIC \
            or struct.unpack_from("<I", b, DESC_OFFSET)[0] != DESC_MAGIC:
        print(f"{sys.argv[1]}: not an ESP-IDF app image", file=sys.stderr)
        return 1
    b[ELF_SHA_OFFSET:ELF_SHA_OFFSET + 32] = bytes(32)
    if b[HASH_APPENDED] == 1:
        b = b[:-32]
    b = b[:-1]
    print(hashlib.sha256(b).hexdigest())
    return 0


if __name__ == "__main__":
    sys.exit(main())
