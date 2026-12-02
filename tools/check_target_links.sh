#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Every call tests/target names is in its image. main.c lists each call of
# fck.h and fck_sys.h in fck_target_all so that each, and what it reaches,
# is linked in CI and not first in somebody's app; this reads the list back
# and asks the linked ELF for each name. One missing means the list is no
# longer kept (the -u in tests/target/main/CMakeLists.txt) or the call was
# never linked.
#
#   usage: tools/check_target_links.sh [<elf>]   (default tests/target/build/fck_target.elf)
#   exit:  0 every call linked, 1 one is not, 2 no ELF or no nm
set -uo pipefail
elf="${1:-}"
if [ -n "$elf" ] && [ -f "$elf" ]; then
    elf="$(cd "$(dirname "$elf")" && pwd -P)/$(basename "$elf")"
fi
cd "$(dirname "$0")/.."
elf="${elf:-tests/target/build/fck_target.elf}"
main="tests/target/main/main.c"
nm="${NM:-riscv32-esp-elf-nm}"
if [ ! -f "$elf" ]; then
    echo "error: no $elf: build tests/target first" >&2
    exit 2
fi
if ! command -v "$nm" > /dev/null 2>&1; then
    echo "error: no $nm on PATH (ESP-IDF's export.sh puts it there)" >&2
    exit 2
fi

# The names between `fck_target_all[] = {` and its `};`.
names="$(awk '/fck_target_all\[\] = \{/ { on = 1; next } on && /^\};/ { exit } on' "$main" \
         | grep -oE '\(const void \*\)[A-Za-z_][A-Za-z_0-9]*' | sed 's/.*)//' | sort -u)"
count="$(printf '%s\n' "$names" | grep -c .)"
if [ "$count" -eq 0 ]; then
    echo "error: no call named in fck_target_all ($main)" >&2
    exit 1
fi

linked="$("$nm" "$elf" | awk '$2 ~ /^[TtWw]$/ { print $3 }' | sort -u)"
missing="$(comm -23 <(printf '%s\n' "$names") <(printf '%s\n' "$linked"))"
if [ -n "$missing" ]; then
    echo "error: named in $main and not in $elf:" >&2
    printf '  %s\n' $missing >&2
    exit 1
fi
echo "links: all ${count} calls of fck_target_all are in the image"
