#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Attaches the module's firmware images to a release, with their SHA-256, so
# that an app writes with fck_flash() the bytes the release means and can pin
# them by hash. The images are the ones the modules leave the factory with,
# tried on modules, not a fresh build: neither ESP-IDF nor NCS builds the same
# bytes on another machine, and a release must carry what was tried.
#
# Before anything is attached, each image is read and must be what this
# checkout's firmware/README.md says the release carries:
#   fck-c5-bootloader.bin       an ESP image for the esp32c5 (magic 0xE9, chip 23)
#   fck-c5-partition-table.bin  an ESP-IDF partition table (0xAA 0x50)
#   fck-c5.bin                  an ESP image for the esp32c5 whose app
#                               description says fck-c5, at the README's version,
#                               built with ESP-IDF v6.1
#   fck-nrf.bin                 an MCUboot image (magic 0x96F3B83D) at the
#                               README's version, linked for the slot at 0xE000
#                               (header 0x800 bytes: the code at 0xE800)
# and each must be the bytes the README lists, and the release must exist and
# name this checkout's commit.
#
#   usage: tools/release_firmware.sh <vX.Y.Z> <dir>            check, write <dir>/SHA256SUMS
#          tools/release_firmware.sh <vX.Y.Z> <dir> --upload   and attach the five files
#   exit:  0 done, 1 an image is not what the README says, 2 bad usage
#
set -euo pipefail
cd "$(dirname "$0")/.."

tag="${1:-}"; dir="${2:-}"; upload="${3:-}"
if ! [[ "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || [ ! -d "$dir" ] \
   || { [ -n "$upload" ] && [ "$upload" != "--upload" ]; }; then
    echo "usage: tools/release_firmware.sh <vX.Y.Z> <dir> [--upload]" >&2
    exit 2
fi

FILES=(fck-c5-bootloader.bin fck-c5-partition-table.bin fck-c5.bin fck-nrf.bin)
for f in "${FILES[@]}"; do
    if [ ! -f "$dir/$f" ]; then
        echo "$dir/$f: missing" >&2
        exit 1
    fi
done

c5_ver="$(sed -nE 's/^`fck-c5` is at \*\*([0-9.]+)\*\*.*/\1/p' firmware/README.md)"
nrf_ver="$(sed -nE 's/^`fck-c5` is at \*\*[0-9.]+\*\* and `fck-nrf` at \*\*([0-9.]+)\*\*.*/\1/p' firmware/README.md)"
if [ -z "$c5_ver" ] || [ -z "$nrf_ver" ]; then
    echo "firmware/README.md does not say which versions this release carries" >&2
    exit 1
fi

python3 -I - "$dir" "$c5_ver" "$nrf_ver" <<'EOF'
import struct, sys
d, c5_ver, nrf_ver = sys.argv[1:4]
bad = []

def esp(name):
    b = open(f"{d}/{name}", "rb").read()
    if len(b) < 24 or b[0] != 0xE9 or struct.unpack_from("<H", b, 12)[0] != 23:
        bad.append(f"{name}: not an ESP image for the esp32c5")
    return b

esp("fck-c5-bootloader.bin")
app = esp("fck-c5.bin")
desc = app[0x20:0x20 + 256]
if len(desc) < 128 or struct.unpack_from("<I", desc, 0)[0] != 0xABCD5432:
    bad.append("fck-c5.bin: no app description")
else:
    field = lambda a, b: desc[a:b].split(b"\0")[0].decode(errors="replace")
    ver, proj, idf = field(16, 48), field(48, 80), field(112, 144)
    if proj != "fck-c5" or ver != c5_ver:
        bad.append(f"fck-c5.bin: {proj} {ver}, and the README says fck-c5 {c5_ver}")
    if not idf.startswith("v6.1"):
        bad.append(f"fck-c5.bin: built with ESP-IDF {idf}, and the README says v6.1")

pt = open(f"{d}/fck-c5-partition-table.bin", "rb").read()
if pt[:2] != b"\xaa\x50":
    bad.append("fck-c5-partition-table.bin: not a partition table")

n = open(f"{d}/fck-nrf.bin", "rb").read()
if len(n) < 32 or struct.unpack_from("<I", n, 0)[0] != 0x96F3B83D:
    bad.append("fck-nrf.bin: not an MCUboot image")
else:
    hdr = struct.unpack_from("<H", n, 8)[0]
    major, minor, rev = struct.unpack_from("<BBH", n, 20)
    if f"{major}.{minor}.{rev}" != nrf_ver:
        bad.append(f"fck-nrf.bin: {major}.{minor}.{rev}, and the README says {nrf_ver}")
    if hdr != 0x800:
        bad.append(f"fck-nrf.bin: header of {hdr:#x} bytes, and the slot's code starts 0x800 in")

for b in bad:
    print(b, file=sys.stderr)
sys.exit(1 if bad else 0)
EOF

# The bytes: each file must be the one firmware/README.md lists, which for fck-c5 is what its
# source builds to (tools/check_firmware.sh --c5-build, in CI).
listed="$(grep -E '^[0-9a-f]{64}  fck-(c5|nrf)[a-z-]*\.bin$' firmware/README.md)"
(cd "$dir" && shasum -a 256 "${FILES[@]}") > "$dir/SHA256SUMS"
if [ "$(cat "$dir/SHA256SUMS")" != "$listed" ]; then
    echo "the images are not the bytes firmware/README.md lists:" >&2
    diff <(printf '%s\n' "$listed") "$dir/SHA256SUMS" >&2 || true
    rm -f "$dir/SHA256SUMS"
    exit 1
fi
echo "fck-c5 ${c5_ver} and fck-nrf ${nrf_ver}:"
cat "$dir/SHA256SUMS"

if [ "$upload" = "--upload" ]; then
    commit="$(git rev-parse HEAD)"
    tagged="$(git rev-parse "${tag}^{commit}" 2>/dev/null || true)"
    if [ "$tagged" != "$commit" ]; then
        echo "this checkout is ${commit:0:7} and ${tag} names '${tagged:0:7}': check out the tag" >&2
        exit 1
    fi
    gh release view "$tag" > /dev/null
    gh release upload "$tag" "${FILES[@]/#/$dir/}" "$dir/SHA256SUMS" --clobber
fi
