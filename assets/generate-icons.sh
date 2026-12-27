#!/bin/sh
# SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
# SPDX-License-Identifier: GPL-3.0-or-later
# Regenerate raster fallbacks from the SVG master (requires Inkscape and ImageMagick 7).
set -eu
asset_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
tmp_dir=$(mktemp -d)
trap 'rm -rf "$tmp_dir"' EXIT HUP INT TERM
for size in 16 24 32 48 64 128 256; do
    inkscape "$asset_dir/quadrawave.svg" --export-type=png \
        --export-width="$size" --export-height="$size" \
        --export-filename="$tmp_dir/icon-$size.png" >/dev/null
done
cp "$tmp_dir/icon-256.png" "$asset_dir/quadrawave.png"
magick "$tmp_dir/icon-16.png" "$tmp_dir/icon-24.png" "$tmp_dir/icon-32.png" \
    "$tmp_dir/icon-48.png" "$tmp_dir/icon-64.png" "$tmp_dir/icon-128.png" \
    "$tmp_dir/icon-256.png" "$asset_dir/quadrawave.ico"
