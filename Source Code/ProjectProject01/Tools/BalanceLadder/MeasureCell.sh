#!/bin/bash
# usage: [PAR=n] MeasureCell.sh <name> <build:yes|no> <measurement:config>...
#   e.g. MeasureCell.sh T4M1 yes T4M1:M1S3 T4M1b:M1S3   -> 60 games (2 x 30) for cell M1
# build=yes: SafeBuild (BuildGuard), then the unit tests ProjectProject01.Bots.AdaptivePolicy + ProjectProject01.Operations;
# a build or test failure stops here. Then each measurement runs on PAR parallel editors (default 2).
# Writes $STATE/job-<name>.out (build, tests, run counts) and $STATE/job-<name>.done ("ok" or "fail").
. "$(dirname "$0")/Common.sh"
N=$1; B=$2; shift 2
O="$STATE/job-$N.out"; rm -f "$STATE/job-$N.done"; : > "$O"
cd "$ROOT" || exit 1
if [ "$B" = yes ]; then
  if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop" >> "$O"; echo fail > "$STATE/job-$N.done"; exit 1; fi
  pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 2>&1 | grep -E "종료 코드|바뀐|error" >> "$O"; [ ${PIPESTATUS[0]} -eq 0 ] || { echo BUILD FAILED >> "$O"; echo fail > "$STATE/job-$N.done"; exit 1; }
  E="$(bash "$TOOLS/FindEditorCmd.sh")"; W=$(cygpath -w "$ROOT/ProjectDFSD.uproject"); U="$LOGS/Ladder-Unit-$N.log"; rm -f "$U"
  "$E" "$W" -ExecCmds="Automation RunTests ProjectProject01.Bots.AdaptivePolicy+ProjectProject01.Operations; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$U")" >/dev/null 2>&1
  tr -d '\000' < "$U" | grep -aoE "Result=\{[A-Za-z]+\} Name=\{[A-Za-z]+\}" | sort | uniq -c >> "$O"
  if tr -d '\000' < "$U" | grep -aq "Result={Fail}" || ! tr -d '\000' < "$U" | grep -aq "Result={Success}"; then echo UNIT FAILED >> "$O"; echo fail > "$STATE/job-$N.done"; exit 1; fi
fi
for j in "$@"; do bash "$TOOLS/RunLadderParallel.sh" "${j%%:*}" "${j##*:}" ${PAR:-2} >> "$O" 2>&1; done
echo ok > "$STATE/job-$N.done"
