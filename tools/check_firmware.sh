#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The module's firmware must stay writable by the Kode, always: that is what
# lets a user recover a module whatever they wrote into it. Two chips, two ways
# to lose that, and this checks both before a firmware leaves the repository.
#
# - The C5 (firmware/fck-c5, and the template in c5/): the Kode writes it
#   through the ROM loader. Secure Boot, flash encryption, the ROM loader's
#   secure or disabled download mode, the app's anti-rollback and any ROM log
#   setting but "always on" burn eFuses the first time the firmware starts, and
#   an eFuse is for good. The bootloader's anti-rollback burns nothing in
#   ESP-IDF v6.1, but it is one step from the eFuses that make the ROM refuse
#   an older bootloader, so it is allowed only where its secure version is the
#   one the README states.
# - The nRF (firmware/fck-nrf): the Kode writes it through MCUboot's serial
#   recovery, which waits on every start and stays when the slot holds no
#   image. A loader without it, a second slot, a key, or an access port locked
#   by a Kconfig line would each take that away.
#
# An option that silently drops out of a configuration still builds, which is
# why this reads what was asked for and, given a build, what was built.
#
#   usage: tools/check_firmware.sh                  the sources: no ESP-IDF, no NCS
#          tools/check_firmware.sh --c5-build DIR   also an ESP-IDF build of a C5
#                                                   firmware: DIR/config/sdkconfig.json
#   exit:  0 all good, 1 a check failed, 2 bad usage
#
set -euo pipefail
cd "$(dirname "$0")/.."

fails=0
sha256() { if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi; }
ok()   { printf '\033[32mok\033[0m    %s\n' "$1"; }
fail() { printf '\033[31mFAIL\033[0m  %s\n' "$1"; fails=$((fails + 1)); }

# The settings that burn a C5's eFuses on its first start, or lock its ROM loader.
C5_FORBIDDEN=(
    CONFIG_SECURE_BOOT
    CONFIG_SECURE_FLASH_ENC_ENABLED
    CONFIG_SECURE_ENABLE_SECURE_ROM_DL_MODE
    CONFIG_SECURE_DISABLE_ROM_DL_MODE
    CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK
    CONFIG_BOOT_ROM_LOG_ALWAYS_OFF
    CONFIG_BOOT_ROM_LOG_ON_GPIO_HIGH
    CONFIG_BOOT_ROM_LOG_ON_GPIO_LOW
)

# What keeps the nRF writable through MCUboot, line by line as sysbuild/mcuboot.conf has it.
NRF_MCUBOOT_REQUIRED=(
    CONFIG_MCUBOOT_SERIAL=y
    CONFIG_BOOT_SERIAL_UART=y
    CONFIG_BOOT_SERIAL_WAIT_FOR_DFU=y
    CONFIG_BOOT_VALIDATE_SLOT0=y
    CONFIG_BOOT_SERIAL_NO_APPLICATION=y
    CONFIG_NCS_MCUBOOT_DISABLE_SELF_RWX=y
    CONFIG_BOOT_MGMT_ECHO=y
    CONFIG_BOOT_WATCHDOG_FEED=y
)
NRF_SYSBUILD_REQUIRED=(
    SB_CONFIG_BOOTLOADER_MCUBOOT=y
    SB_CONFIG_MCUBOOT_MODE_SINGLE_APP=y
    SB_CONFIG_BOOT_SIGNATURE_TYPE_NONE=y
)
# The recovery window the SDK's fck_flash() and fck_rescue_probe() are timed for, in ms.
NRF_DFU_WAIT_MIN=3000

# ---- The C5's sdkconfig.defaults -----------------------------------------------

for f in firmware/fck-c5/sdkconfig.defaults c5/sdkconfig.defaults; do
    bad=()
    for k in "${C5_FORBIDDEN[@]}"; do
        if grep -Eq "^${k}=y" "$f"; then
            bad+=("$k")
        fi
    done
    if [ "${#bad[@]}" -eq 0 ]; then
        ok "$f burns no eFuse and keeps the ROM loader open"
    else
        fail "$f sets ${bad[*]}: the Kode could not write that C5 again"
    fi
    if grep -Eq '^CONFIG_BOOT_ROM_LOG_ALWAYS_ON=y' "$f"; then
        ok "$f leaves the ROM's log always on (fck_rescue_probe() reads it)"
    else
        fail "$f does not say CONFIG_BOOT_ROM_LOG_ALWAYS_ON=y"
    fi
done

# The bootloader's anti-rollback: allowed, at the secure version the README states.
f=firmware/fck-c5/sdkconfig.defaults
if grep -Eq '^CONFIG_BOOTLOADER_ANTI_ROLLBACK_ENABLE=y' "$f"; then
    sv="$(sed -nE 's/^CONFIG_BOOTLOADER_SECURE_VERSION=([0-9]+)$/\1/p' "$f")"
    if [ -n "$sv" ] && grep -Eq "secure version ${sv}\b|secure version \*\*${sv}\*\*" firmware/README.md; then
        ok "$f: the bootloader's secure version ${sv} is the README's"
    else
        fail "$f: the bootloader's secure version '${sv}' is not the one firmware/README.md states"
    fi
fi

# Each firmware's own guard: the same refusal when it builds, for a menuconfig that never reads the
# defaults. fck-c5's is in its CMake, so that a version's image stays the bytes it was released as.
before=$fails
for k in "${C5_FORBIDDEN[@]}"; do
    grep -qw "${k#CONFIG_}" firmware/fck-c5/main/CMakeLists.txt \
        || fail "firmware/fck-c5/main/CMakeLists.txt does not refuse $k"
    grep -qw "$k" c5/main/main.c || fail "c5/main/main.c does not refuse $k"
done
[ "$fails" -eq "$before" ] && ok "fck-c5 and the c5/ template refuse to build with any of them"

# ---- The nRF's MCUboot ---------------------------------------------------------

f=firmware/fck-nrf/sysbuild/mcuboot.conf
missing=()
for l in "${NRF_MCUBOOT_REQUIRED[@]}"; do
    grep -qx "$l" "$f" || missing+=("$l")
done
if [ "${#missing[@]}" -eq 0 ]; then
    ok "$f keeps serial recovery, waits on every start and stays when the slot is empty"
else
    fail "$f lacks ${missing[*]}"
fi
wait_ms="$(sed -nE 's/^CONFIG_BOOT_SERIAL_WAIT_FOR_DFU_TIMEOUT=([0-9]+)$/\1/p' "$f")"
if [ -n "$wait_ms" ] && [ "$wait_ms" -ge "$NRF_DFU_WAIT_MIN" ]; then
    ok "$f waits ${wait_ms} ms for the host on every start"
else
    fail "$f waits '${wait_ms}' ms: fck_flash() is timed for ${NRF_DFU_WAIT_MIN} ms or more"
fi

f=firmware/fck-nrf/sysbuild.conf
missing=()
for l in "${NRF_SYSBUILD_REQUIRED[@]}"; do
    grep -qx "$l" "$f" || missing+=("$l")
done
if [ "${#missing[@]}" -eq 0 ]; then
    ok "$f: MCUboot, one slot, no key"
else
    fail "$f lacks ${missing[*]}"
fi

# No Kconfig line may lock the nRF's access port or its erase: SWD is the last way back.
locks="$(grep -rEn '^(SB_)?CONFIG_[A-Z0-9_]*(APPROTECT|ERASEPROTECT)[A-Z0-9_]*=y' firmware/fck-nrf \
         --include='*.conf' || true)"
if [ -z "$locks" ]; then
    ok "firmware/fck-nrf locks neither the access port nor the erase"
else
    fail "firmware/fck-nrf locks the nRF: ${locks}"
fi

# The map: MCUboot within the 31 KB the nRF54L15 can close to the image, the image's code at 0xE800.
f=firmware/fck-nrf/pm_static.yml
mcuboot_end="$(awk '/^mcuboot:/{m=1} m&&/end_address:/{print $2; exit}' "$f")"
app_addr="$(awk '/^app:/{m=1} m&&/address:/{print $2; exit}' "$f")"
if [ "$mcuboot_end" = "0x7c00" ] && [ "$app_addr" = "0xe800" ]; then
    ok "$f: MCUboot ends at 0x7C00, the image's code starts at 0xE800"
else
    fail "$f: MCUboot ends at '${mcuboot_end}' and the image at '${app_addr}' (want 0x7c00 and 0xe800)"
fi

# ---- One version, said once ----------------------------------------------------

c5_ver="$(sed -nE 's/^set\(PROJECT_VER "([0-9.]+)"\)$/\1/p' firmware/fck-c5/CMakeLists.txt)"
nrf_ver="$(awk -F' = ' '/^VERSION_MAJOR/{a=$2} /^VERSION_MINOR/{b=$2} /^PATCHLEVEL/{c=$2} END{print a"."b"."c}' \
           firmware/fck-nrf/VERSION)"
if grep -q "\`fck-c5\` is at \*\*${c5_ver}\*\* and \`fck-nrf\` at \*\*${nrf_ver}\*\*" firmware/README.md; then
    ok "firmware/README.md states fck-c5 ${c5_ver} and fck-nrf ${nrf_ver}, as their builds do"
else
    fail "firmware/README.md does not say fck-c5 ${c5_ver} and fck-nrf ${nrf_ver}"
fi

sdk_ver="$(sed -nE 's/^version: "([0-9]+\.[0-9]+)\.[0-9]+"$/\1/p' components/fck/idf_component.yml)"
h_major="$(sed -nE 's/^#define FCK_VERSION_MAJOR ([0-9]+)U.*/\1/p' components/fck/include/fck.h)"
h_minor="$(sed -nE 's/^#define FCK_VERSION_MINOR ([0-9]+)U.*/\1/p' components/fck/include/fck.h)"
if [ "${h_major}.${h_minor}" = "$sdk_ver" ]; then
    ok "fck.h's FCK_VERSION_MAJOR/MINOR are the manifest's ${sdk_ver}"
else
    fail "fck.h says ${h_major}.${h_minor} and components/fck/idf_component.yml ${sdk_ver}"
fi

# ---- A C5 build, when one is given -------------------------------------------

if [ "${1:-}" = "--c5-build" ]; then
    dir="${2:-}"
    json="${dir}/config/sdkconfig.json"
    if [ ! -f "$json" ]; then
        echo "usage: tools/check_firmware.sh [--c5-build DIR]  (no ${json})" >&2
        exit 2
    fi
    if out="$(python3 - "$json" "${C5_FORBIDDEN[@]}" <<'EOF'
import json, sys
cfg = json.load(open(sys.argv[1]))
bad = [k for k in sys.argv[2:] if cfg.get(k.removeprefix("CONFIG_")) is True]
if cfg.get("IDF_TARGET") != "esp32c5":
    bad.append("IDF_TARGET=" + str(cfg.get("IDF_TARGET")))
if cfg.get("BOOT_ROM_LOG_ALWAYS_ON") is not True:
    bad.append("BOOT_ROM_LOG_ALWAYS_ON off")
print(" ".join(bad))
sys.exit(1 if bad else 0)
EOF
    )"; then
        ok "${dir}: built for the esp32c5 with no eFuse setting and the ROM's log on"
    else
        fail "${dir}: built with ${out}"
    fi
    # fck-c5 builds reproducibly (firmware/README.md): its bootloader and table to the bytes the README
    # lists, its app to the content it lists, which leaves out the ELF's SHA-256 and what hashes it. A
    # build of anything else (the c5/ template) is not fck-c5 and has no line there.
    proj="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get("project_name",""))' \
            "${dir}/project_description.json" 2>/dev/null || true)"
    if [ "$proj" = "fck-c5" ]; then
        for pair in "bootloader/bootloader.bin:fck-c5-bootloader.bin" \
                    "partition_table/partition-table.bin:fck-c5-partition-table.bin"; do
            built="${dir}/${pair%%:*}"; name="${pair#*:}"
            want="$(sed -nE "s/^([0-9a-f]{64})  ${name//./\\.}\$/\1/p" firmware/README.md)"
            got="$(sha256 "$built" 2>/dev/null | cut -d' ' -f1)"
            if [ -n "$want" ] && [ "$got" = "$want" ]; then
                ok "${name}: built to the bytes firmware/README.md lists"
            else
                fail "${name}: built to '${got:0:12}', and firmware/README.md lists '${want:0:12}'"
            fi
        done
        want="$(sed -nE 's/^([0-9a-f]{64})  fck-c5\.bin, its content$/\1/p' firmware/README.md)"
        got="$(python3 tools/c5_content.py "${dir}/fck-c5.bin" 2>/dev/null || true)"
        if [ -n "$want" ] && [ "$got" = "$want" ]; then
            ok "fck-c5.bin: built to the content firmware/README.md lists"
        else
            fail "fck-c5.bin: built to content '${got:0:12}', and firmware/README.md lists '${want:0:12}'"
        fi
    fi
    # The ESP-IDF the README names: another one builds another bootloader.
    idf="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1])).get("git_revision",""))' \
           "${dir}/project_description.json" 2>/dev/null || true)"
    if [[ "$idf" == v6.1* ]]; then
        ok "${dir}: ESP-IDF ${idf}"
    else
        fail "${dir}: ESP-IDF '${idf}', and firmware/README.md says v6.1"
    fi
elif [ -n "${1:-}" ]; then
    echo "usage: tools/check_firmware.sh [--c5-build DIR]" >&2
    exit 2
fi

if [ "$fails" -ne 0 ]; then
    echo "$fails check(s) failed" >&2
    exit 1
fi
