#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Download one file from the GNU archive, trying several mirrors in turn.
# Usage: gnu-fetch.sh <path below /gnu/>, e.g. binutils/binutils-2.32.tar.xz
# The mirror list comes from the GNU_MIRRORS environment variable.

file=$(basename "$1")
for mirror in $GNU_MIRRORS; do
    if wget -q --timeout=60 --tries=2 -O "$file" "$mirror/$1"; then
        exit 0
    fi
    echo "gnu-fetch: $mirror/$1 failed, trying next mirror" >&2
    rm -f "$file"
done

echo "gnu-fetch: could not download $1" >&2
exit 1
