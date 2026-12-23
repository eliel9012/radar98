#!/bin/sh
# Cross-compile RADAR98.EXE on Linux or macOS with Open Watcom v2 (https://github.com/open-watcom/open-watcom-v2).
# Usage: WATCOM=/path/to/ow ./build.sh
set -e
: "${WATCOM:?set WATCOM to the Open Watcom directory}"
export PATH="$WATCOM/armo64:$WATCOM/bino64:$WATCOM/binl64:$WATCOM/binl:$PATH" INCLUDE="$WATCOM/h:$WATCOM/h/nt"
cd "$(dirname "$0")"
[ -f RADAR98.ICO ] || python3 mkicon.py
wcl386 -q -cc -bt=nt -l=nt_win -w4 -os -s -fe=RADAR98.EXE RADAR98.C wsock32.lib
wrc -q -bt=nt -r RADAR98.RC -fo=RADAR98.RES
wrc -q -bt=nt RADAR98.RES RADAR98.EXE
rm -f RADAR98.o RADAR98.obj RADAR98.RES
ls -l RADAR98.EXE
