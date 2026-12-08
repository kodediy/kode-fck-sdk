#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The SDK's C under components/ in the house style of kode-sdk, as .clang-format
# describes it: braces on lines of their own, a space inside the parentheses of
# if, for, while and switch, case labels indented. clang-format at the version
# CLANG_FORMAT_VERSION names, since another one may lay a line out otherwise.
#
#   usage: tools/check_format.sh          judge: list each file it would change
#          tools/check_format.sh --fix    rewrite them in place
#   exit:  0 all in style, 1 a file is not, 2 no clang-format of that version
#
# pip install clang-format==23.1.5 puts it on PATH.
set -uo pipefail
cd "$(dirname "$0")/.."

CLANG_FORMAT_VERSION="23.1.5"
cf="${CLANG_FORMAT:-clang-format}"
if ! "$cf" --version 2>/dev/null | grep -q "version ${CLANG_FORMAT_VERSION}"; then
    echo "clang-format ${CLANG_FORMAT_VERSION} is needed: pip install clang-format==${CLANG_FORMAT_VERSION}" >&2
    exit 2
fi

files=()
while IFS= read -r f; do files+=("$f"); done < <(find components -name '*.[ch]' -not -path '*/vendor/*' | sort)

if [ "${1:-}" = "--fix" ]; then
    "$cf" --style=file -i "${files[@]}"
    exit 0
fi
bad=0
for f in "${files[@]}"; do
    if ! "$cf" --style=file --dry-run -Werror "$f" > /dev/null 2>&1; then
        echo "not in style: $f (tools/check_format.sh --fix)"
        bad=1
    fi
done
[ "$bad" -eq 0 ] && echo "format: ${#files[@]} files in style"
exit "$bad"
