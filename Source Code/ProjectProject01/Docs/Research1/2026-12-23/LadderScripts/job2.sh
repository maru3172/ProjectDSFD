# usage: [PAR=n] job2.sh <name> <build:yes|no> <dir:config>... : like job.sh but each config runs on PAR parallel editors (default 2)
S="$(dirname "$0")"; N=$1; B=$2; shift 2
O="$S/job-$N.out"; rm -f "$S/job-$N.done"; : > "$O"
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if [ "$B" = yes ]; then
  if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop" >> "$O"; echo fail > "$S/job-$N.done"; exit 1; fi
  pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 2>&1 | grep -E "종료 코드|바뀐|error" >> "$O"; [ ${PIPESTATUS[0]} -eq 0 ] || { echo BUILD FAILED >> "$O"; echo fail > "$S/job-$N.done"; exit 1; }
  E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
  "$E" "$W" -ExecCmds="Automation RunTests ProjectProject01.Bots.AdaptivePolicy+ProjectProject01.Operations; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/Saved/Logs/Ladder-Unit-cycle.log")" >/dev/null 2>&1
  tr -d '\000' < Saved/Logs/Ladder-Unit-cycle.log | grep -aoE "Result=\{[A-Za-z]+\} Name=\{[A-Za-z]+\}" | sort | uniq -c >> "$O"
  tr -d '\000' < Saved/Logs/Ladder-Unit-cycle.log | grep -aq "Result={Fail}" && { echo UNIT FAILED >> "$O"; echo fail > "$S/job-$N.done"; exit 1; }
fi
for j in "$@"; do bash "$S/ladderPar.sh" "${j%%:*}" "${j##*:}" ${PAR:-2} >> "$O" 2>&1; done
echo ok > "$S/job-$N.done"
