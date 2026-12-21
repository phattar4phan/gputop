#!/bin/sh
set -eu

out=${1:-gputop-capture.tar.gz}
tmp=$(mktemp -d)

trap 'rm -rf "$tmp"' EXIT

mkdir -p "$tmp/sys"
mkdir -p "$tmp/proc"

cp -r /sys/class/drm "$tmp/sys/" 2>/dev/null || true
cp -r /sys/class/hwmon "$tmp/sys/" 2>/dev/null || true

for f in /proc/[0-9]*/fdinfo/*; do
    if grep -q '^drm-driver:' "$f" 2>/dev/null; then
        pid_dir=$(dirname "$(dirname "$f")")
        dest="$tmp/proc/$(basename "$pid_dir")"

        mkdir -p "$dest"
        cp "$f" "$dest/$(basename "$f")" 2>/dev/null || true
    fi
done

tar -czf "$out" -C "$tmp" sys proc

echo "wrote $out"
