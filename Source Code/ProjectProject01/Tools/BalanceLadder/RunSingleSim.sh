#!/bin/bash
# usage: RunSingleSim.sh <out dir> <bot: lb|nl> <route: long|short> <test> [runs=120] [extra editor args...]
#   e.g. RunSingleSim.sh Saved/SimLogs/run1/lb lb long Partner.Reactive 120 -SingleSimMannequinAI=TwoStage
#        RunSingleSim.sh Saved/SimLogs/run1/nl nl short Partner.Simple 120 -SingleSimMannequinAI=TwoStage "-PartnerSet=GuardSightRadius=2000"
#        RunSingleSim.sh Saved/SimLogs/chase/lb lb long Chase.TwoStage 120
# One editor runs ProjectProject01.Simulation.SingleCompare.<test> on the fire-shutter map (LevelTest01 exit copied) and
# writes <out dir>/<route>_<test>.log; every run is one "[SingleSim] Run=..." line (columns: Docs/PartnerComparisonData/README.md).
# bot lb = looks back 1 s on footsteps behind (-SingleSimLookBack), nl = never looks back. long = 4 waypoints (~300 m, run
# number = route seed), short = start -> exit (~16 s). Run several in the background for parallel editors (at most 2 on a laptop).
. "$(dirname "$0")/Common.sh"
OUT="$1"; BOT="$2"; ROUTE="$3"; TEST="$4"; RUNS="${5:-120}"; shift 5 2>/dev/null || shift $#
[ -n "$TEST" ] || { sed -n 2,12p "$0"; exit 1; }
case "$OUT" in /*|?:*) ;; *) OUT="$ROOT/$OUT";; esac; mkdir -p "$OUT"
E="$(bash "$TOOLS/FindEditorCmd.sh")"; W=$(cygpath -w "$ROOT/ProjectDFSD.uproject")
A="-SingleSimMap=ShutterGeneratorTestLevel -SingleSimExitFrom=LevelTest01 -SingleSimRuns=$RUNS"
[ "$BOT" = lb ] && A="$A -SingleSimLookBack"; [ "$ROUTE" = long ] && A="$A -SingleSimWaypoints=4"
L="$OUT/${ROUTE}_$(echo "$TEST" | tr '.' '_').log"
"$E" "$W" "-ExecCmds=Automation RunTests ProjectProject01.Simulation.SingleCompare.$TEST; Quit" -unattended -nopause -nosplash -RenderOffscreen $A "$@" "-abslog=$(cygpath -w "$L")" > /dev/null 2>&1
echo "$(date +%m-%d\ %H:%M) $BOT/$ROUTE $TEST exit $? runs=$(tr -d '\000' < "$L" | grep -a '\[SingleSim\] Run=' | grep -avc LogAutomation)"
