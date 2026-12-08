#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Exercises tools/check_firmware.sh: each case copies the files it reads into
# a scratch tree, breaks one thing the way a careless change would, and expects
# the check to say so. No ESP-IDF, no NCS.
#   usage: tools/test_check_firmware.sh
#   exit:  0 all cases passed, 1 something regressed
set -uo pipefail
cd "$(dirname "$0")/.."
root="$PWD"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
fail=0

FILES=(
    tools/check_firmware.sh
    tools/c5_content.py
    firmware/README.md
    firmware/fck-c5/CMakeLists.txt
    firmware/fck-c5/sdkconfig.defaults
    firmware/fck-c5/main/CMakeLists.txt
    firmware/fck-nrf/VERSION
    firmware/fck-nrf/pm_static.yml
    firmware/fck-nrf/prj.conf
    firmware/fck-nrf/sysbuild.conf
    firmware/fck-nrf/sysbuild/mcuboot.conf
    c5/sdkconfig.defaults
    c5/main/main.c
    components/fck/idf_component.yml
    components/fck/include/fck.h
)

fresh() {   # fresh <case>: a copy of what the check reads, as the repository has it
    local d="$work/$1"
    for f in "${FILES[@]}"; do
        mkdir -p "$d/$(dirname "$f")"
        cp "$root/$f" "$d/$f"
    done
    printf '%s' "$d"
}

check() {   # check <name> <tree> <expected_exit> [<text expected in the output>] [args...]
    local name="$1" d="$2" expected_exit="$3" expected_text="${4:-}"
    shift 4 2>/dev/null || shift $#
    local out rc
    out="$(bash "$d/tools/check_firmware.sh" "$@" 2>&1)"
    rc=$?
    if [ "$rc" -ne "$expected_exit" ]; then
        printf 'FAIL  %s  expected exit %s, got %s\n%s\n' "$name" "$expected_exit" "$rc" "$out"
        fail=1
    elif [ -n "$expected_text" ] && ! printf '%s' "$out" | grep -qF -- "$expected_text"; then
        printf 'FAIL  %s  expected "%s" in:\n%s\n' "$name" "$expected_text" "$out"
        fail=1
    else
        printf 'ok    %s\n' "$name"
    fi
}

# ---- the repository as it is ------------------------------------------------
d="$(fresh clean)"
check clean "$d" 0 "locks neither the access port nor the erase"

# ---- the C5: what burns eFuses ----------------------------------------------
d="$(fresh c5_secure_boot)"
echo 'CONFIG_SECURE_BOOT=y' >> "$d/firmware/fck-c5/sdkconfig.defaults"
check c5_secure_boot "$d" 1 "sets CONFIG_SECURE_BOOT"

d="$(fresh template_flash_enc)"
echo 'CONFIG_SECURE_FLASH_ENC_ENABLED=y' >> "$d/c5/sdkconfig.defaults"
check template_flash_enc "$d" 1 "c5/sdkconfig.defaults sets CONFIG_SECURE_FLASH_ENC_ENABLED"

d="$(fresh c5_no_download)"
echo 'CONFIG_SECURE_DISABLE_ROM_DL_MODE=y' >> "$d/firmware/fck-c5/sdkconfig.defaults"
check c5_no_download "$d" 1 "CONFIG_SECURE_DISABLE_ROM_DL_MODE"

d="$(fresh c5_rom_log)"
sed -i.bak 's/^CONFIG_BOOT_ROM_LOG_ALWAYS_ON=y$/CONFIG_BOOT_ROM_LOG_ALWAYS_OFF=y/' "$d/firmware/fck-c5/sdkconfig.defaults"
check c5_rom_log "$d" 1 "does not say CONFIG_BOOT_ROM_LOG_ALWAYS_ON=y"

d="$(fresh c5_secure_version)"
sed -i.bak 's/^CONFIG_BOOTLOADER_SECURE_VERSION=.*/CONFIG_BOOTLOADER_SECURE_VERSION=5/' "$d/firmware/fck-c5/sdkconfig.defaults"
check c5_secure_version "$d" 1 "secure version '5'"

d="$(fresh c5_guard_gone)"
sed -i.bak '/SECURE_DISABLE_ROM_DL_MODE/d' "$d/firmware/fck-c5/main/CMakeLists.txt"
check c5_guard_gone "$d" 1 "does not refuse CONFIG_SECURE_DISABLE_ROM_DL_MODE"

# ---- the nRF: what keeps it writable ----------------------------------------
d="$(fresh nrf_no_recovery)"
sed -i.bak '/^CONFIG_BOOT_SERIAL_NO_APPLICATION=y$/d' "$d/firmware/fck-nrf/sysbuild/mcuboot.conf"
check nrf_no_recovery "$d" 1 "lacks CONFIG_BOOT_SERIAL_NO_APPLICATION=y"

d="$(fresh nrf_short_wait)"
sed -i.bak 's/^CONFIG_BOOT_SERIAL_WAIT_FOR_DFU_TIMEOUT=.*/CONFIG_BOOT_SERIAL_WAIT_FOR_DFU_TIMEOUT=500/' \
    "$d/firmware/fck-nrf/sysbuild/mcuboot.conf"
check nrf_short_wait "$d" 1 "waits '500' ms"

d="$(fresh nrf_two_slots)"
sed -i.bak '/^SB_CONFIG_MCUBOOT_MODE_SINGLE_APP=y$/d' "$d/firmware/fck-nrf/sysbuild.conf"
check nrf_two_slots "$d" 1 "lacks SB_CONFIG_MCUBOOT_MODE_SINGLE_APP=y"

d="$(fresh nrf_approtect)"
echo 'CONFIG_NRF_APPROTECT_LOCK=y' >> "$d/firmware/fck-nrf/prj.conf"
check nrf_approtect "$d" 1 "locks the nRF"

d="$(fresh nrf_map)"
perl -pi -e 's/end_address: 0x7c00/end_address: 0x8000/' "$d/firmware/fck-nrf/pm_static.yml"
check nrf_map "$d" 1 "MCUboot ends at '0x8000'"

# ---- the versions -----------------------------------------------------------
d="$(fresh c5_version)"
sed -i.bak 's/^set(PROJECT_VER "[0-9.]*")$/set(PROJECT_VER "9.9.9")/' "$d/firmware/fck-c5/CMakeLists.txt"
check c5_version "$d" 1 "does not say fck-c5 9.9.9"

d="$(fresh header_version)"
sed -i.bak 's/^#define FCK_VERSION_MINOR [0-9]*U/#define FCK_VERSION_MINOR 99U/' "$d/components/fck/include/fck.h"
check header_version "$d" 1 "fck.h says"

# ---- a C5 build ---------------------------------------------------------------
d="$(fresh build_clean)"
mkdir -p "$d/b/config"
echo '{"IDF_TARGET": "esp32c5", "BOOT_ROM_LOG_ALWAYS_ON": true, "SECURE_BOOT": false}' > "$d/b/config/sdkconfig.json"
echo '{"git_revision": "v6.1"}' > "$d/b/project_description.json"
check build_clean "$d" 0 "no eFuse setting" --c5-build "$d/b"

d="$(fresh build_burns)"
mkdir -p "$d/b/config"
echo '{"IDF_TARGET": "esp32c5", "BOOT_ROM_LOG_ALWAYS_ON": true, "SECURE_FLASH_ENC_ENABLED": true}' \
    > "$d/b/config/sdkconfig.json"
echo '{"git_revision": "v6.1"}' > "$d/b/project_description.json"
check build_burns "$d" 1 "built with CONFIG_SECURE_FLASH_ENC_ENABLED" --c5-build "$d/b"

d="$(fresh build_other_idf)"
mkdir -p "$d/b/config"
echo '{"IDF_TARGET": "esp32c5", "BOOT_ROM_LOG_ALWAYS_ON": true}' > "$d/b/config/sdkconfig.json"
echo '{"git_revision": "v6.0.1"}' > "$d/b/project_description.json"
check build_other_idf "$d" 1 "ESP-IDF 'v6.0.1'" --c5-build "$d/b"

d="$(fresh build_other_bytes)"
mkdir -p "$d/b/config" "$d/b/bootloader" "$d/b/partition_table"
echo '{"IDF_TARGET": "esp32c5", "BOOT_ROM_LOG_ALWAYS_ON": true}' > "$d/b/config/sdkconfig.json"
echo '{"git_revision": "v6.1", "project_name": "fck-c5"}' > "$d/b/project_description.json"
printf 'not fck-c5' > "$d/b/fck-c5.bin"
printf 'x' > "$d/b/bootloader/bootloader.bin"
printf 'x' > "$d/b/partition_table/partition-table.bin"
check build_other_bytes "$d" 1 "fck-c5.bin: built to" --c5-build "$d/b"

# Two builds of fck-c5 that differ only in the ELF's SHA-256 (and so the image's checksum and hash):
# the same content, as macOS and the Linux of CI build it. Another byte of code is another content.
d="$(fresh build_same_content)"
mkdir -p "$d/b/config" "$d/b/bootloader" "$d/b/partition_table"
echo '{"IDF_TARGET": "esp32c5", "BOOT_ROM_LOG_ALWAYS_ON": true}' > "$d/b/config/sdkconfig.json"
echo '{"git_revision": "v6.1", "project_name": "fck-c5"}' > "$d/b/project_description.json"
python3 - "$d" <<'PY'
import hashlib, re, struct, sys
d = sys.argv[1]
def app(elf_sha, code):
    b = bytearray(0x200)
    b[0], b[1], b[23] = 0xE9, 2, 1
    struct.pack_into("<I", b, 0x20, 0xABCD5432)
    b[0xB0:0xD0] = elf_sha
    b[0x100:0x100 + len(code)] = code
    b += bytes([0x42]) + hashlib.sha256(b).digest()
    return bytes(b)
open(f"{d}/b/fck-c5.bin", "wb").write(app(b"\x11" * 32, b"code"))
open(f"{d}/other.bin", "wb").write(app(b"\x22" * 32, b"code"))
open(f"{d}/changed.bin", "wb").write(app(b"\x11" * 32, b"codf"))
open(f"{d}/b/bootloader/bootloader.bin", "wb").write(b"boot")
open(f"{d}/b/partition_table/partition-table.bin", "wb").write(b"table")
content = hashlib.sha256(app(b"\0" * 32, b"code")[:-33]).hexdigest()
r = open(f"{d}/firmware/README.md").read()
r = re.sub(r"^[0-9a-f]{64}  fck-c5\.bin, its content$", content + "  fck-c5.bin, its content", r, flags=re.M)
r = re.sub(r"^[0-9a-f]{64}  fck-c5-bootloader\.bin$", hashlib.sha256(b"boot").hexdigest() + "  fck-c5-bootloader.bin", r, flags=re.M)
r = re.sub(r"^[0-9a-f]{64}  fck-c5-partition-table\.bin$", hashlib.sha256(b"table").hexdigest() + "  fck-c5-partition-table.bin", r, flags=re.M)
open(f"{d}/firmware/README.md", "w").write(r)
PY
check build_same_content "$d" 0 "built to the content firmware/README.md lists" --c5-build "$d/b"
cp "$d/other.bin" "$d/b/fck-c5.bin"
check build_other_elf "$d" 0 "built to the content firmware/README.md lists" --c5-build "$d/b"
cp "$d/changed.bin" "$d/b/fck-c5.bin"
check build_other_code "$d" 1 "fck-c5.bin: built to content" --c5-build "$d/b"

d="$(fresh build_missing)"
check build_missing "$d" 2 "no" --c5-build "$d/nowhere"

if [ "$fail" -eq 0 ]; then
    echo "all cases passed"
else
    echo "one or more cases failed"
fi
exit "$fail"
