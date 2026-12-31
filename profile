#!/bin/sh
# Collect 32 device intervals after warmup, never a CPU approximation.
set -eu
cd "$(dirname "$0")"
case "${1:-}" in 960|1920|2560|3840) width=$1;; *) echo 'usage: ./profile 960|1920|2560|3840 [directory]' >&2; exit 2;; esac
dir=${2:-out/profile-${BU_BACKEND:-wgpu}-$width}
mkdir -p "$dir"
./dev build >&2
for mode in compact visibility resolve; do
    set -- "boat-$mode"
    if [ "$width" != 960 ]; then set -- "$@" "$width"; fi
    BU_PROFILE=1 ./dev "$@" >"$dir/$mode.csv" 2>"$dir/$mode.log" || { cat "$dir/$mode.log" >&2; exit 1; }
    test "$(wc -l < "$dir/$mode.csv")" -eq 33
    cat "$dir/$mode.log" >&2
done
