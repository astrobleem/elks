#!/bin/sh
# Use the Open Watcom binl64 (or other host) directory in PATH.
set -eu
src=$(CDPATH= cd "$(dirname "$0")" && pwd)
cd "${1:?usage: build.sh output-directory}"
wcc -bt=windows -0 -ms -s -zu -zl -fo=base.obj "$src/base.c"
wcc -bt=windows -0 -ms -s -zu -zl -fo=front.obj "$src/front.c"
wlink format windows dll name wbase.dll file base.obj option nodefaultlibs \
    disable 1121 export _Bump.1, _Explicit.2
wlink format windows dll name wfront.dll file front.obj option nodefaultlibs \
    disable 1121 export _ByName.1, _ByOrdinal.2 \
    import _Bump WBASE._Bump, _Explicit WBASE.2, _Inc ELKS.INC
top=$(CDPATH= cd "$src/../../../.." && pwd)
cp "$top/include/kmodlpt.h" KMODLPT.H
wcc -bt=windows -0 -ms -s -zu -zl -i=. -fo=printer.obj "$src/../stock-c/PRINTER.C"
wlink format windows dll name printer.dll file printer.obj option nodefaultlibs \
    disable 1121 export _LptOp1.1, _CheckGate.2 import _Emit ELKS.LPTEMIT1
