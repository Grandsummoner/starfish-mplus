#!/bin/bash
# Builds libstarfish.so for the Maschine+ (x86-64 Linux, glibc 2.35).
#   tools/build.sh STARFISH_DIR      STARFISH_DIR = a checkout of Grandsummoner/starfish with base/ (fm1-base) filled in
# Needs: python3 with the ziglang package (pip install ziglang), Pillow (pip install pillow).
set -e
HERE="$(cd "$(dirname "$0")/.." && pwd)"
export STARFISH="$(cd "${1:?usage: tools/build.sh STARFISH_DIR}" && pwd)"
export MP_ROOT="$HERE"
export REALCC="${REALCC:-python3 -m ziglang cc -target x86_64-linux-gnu.2.35}"
export CC="$HERE/tools/ccwrap.sh"
rm -rf "$STARFISH/app/build/host"
python3 "$STARFISH/base/tools/build.py" "$STARFISH/app" --host
mkdir -p "$HERE/build"
cp "$STARFISH/app/build/host/starfish_host" "$HERE/build/libstarfish.so"
echo "built $HERE/build/libstarfish.so"
