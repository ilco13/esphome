#!/bin/sh
# One source tree, two boards, two perfboards. Usage:
#   tools/build.sh p4-v1|p4-v2|s3-v1|s3-v2 [idf.py arguments, default: build]
#   tools/build.sh s3-v1 -p /dev/cu.usbmodemXXXX flash
# Each variant has its own build directory and sdkconfig: build_<variant>/. OTA image: build_<variant>/linky_eau.bin
set -e
v=$1
case "$v" in
    p4-v1|p4-v2) target=esp32p4 ;;
    s3-v1|s3-v2) target=esp32s3 ;;
    *) sed -n '2,5s/^# *//p' "$0"; exit 1 ;;
esac
shift
[ $# -gt 0 ] || set -- build
cd "$(dirname "$0")/.."
d=build_$(echo "$v" | tr - _)
defaults=sdkconfig.defaults
case "$v" in *-v2) defaults="$defaults;sdkconfig.plaque_v2" ;; esac
# settings files changed since the last build: start again from them (menuconfig changes go to sdkconfig.old)
for f in sdkconfig.defaults sdkconfig.defaults.$target sdkconfig.plaque_v2; do
    if [ -f "$d/sdkconfig" ] && [ "$f" -nt "$d/sdkconfig" ]; then mv "$d/sdkconfig" "$d/sdkconfig.old"; fi
done
git=$(git describe --always --exclude='*' --abbrev=7 --dirty=+ 2>/dev/null || true)
exec idf.py -B "$d" -D IDF_TARGET=$target -D SDKCONFIG="$d/sdkconfig" -D "SDKCONFIG_DEFAULTS=$defaults" -D "APP_GIT=$git" "$@"
