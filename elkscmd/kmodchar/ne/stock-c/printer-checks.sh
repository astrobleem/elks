#!/bin/sh
# Build Open Watcom regression DLLs for lpnecheck. Use one at a time
# as /root/printer.dll; run lpnecheck scalar, bulk, or guard accordingly.
set -eu
src=$(CDPATH= cd "$(dirname "$0")" && pwd)
out=${1:?usage: printer-checks.sh output-dir}
mkdir -p "$out"
out=$(CDPATH= cd "$out" && pwd)
cp "$src/../../../../include/kmodlpt.h" "$out/KMODLPT.H"
for mode in scalar bulk guard; do
    mkdir -p "$out/$mode"
    (
        cd "$out/$mode"
        common='_LptOp1.1,_CheckGate.2'
        source=PRINTER.C
        case "$mode" in
        scalar) set -- -dLPT_GATE_AUDIT
            imports='_Emit ELKS.LPTEMIT1' ;;
        bulk) set -- -dLPT_BULK -dLPT_GATE_AUDIT
            imports='_WriteSpan ELKS.LPTWRITE1' ;;
        guard) set --
            imports='_Emit ELKS.LPTEMIT1,_WriteSpan ELKS.LPTWRITE1'
            source=SPANGUAR.C ;;
        esac
        case "$mode" in
        guard) exports="$common,_GuardPass.3" ;;
        *) exports="$common,_GateCalls.3,_BusyCalls.4,_ShortBusy.5" ;;
        esac
        wcc -bt=windows -0 -ms -s -zu -zl "-i=$out" "$@" -fo=printer.obj "$src/$source"
        # import grammar is: internal-name module.external-name, ...
        wlink format windows dll name printer.dll file printer.obj option nodefaultlibs \
            disable 1121 export "$exports" import $imports
    )
done
