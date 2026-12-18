#!/bin/bash
# usage: RunLadderParallel.sh <measurement> <config> [editors=2] [runs=30]
#   e.g. RunLadderParallel.sh T4M1 M1S3 2 30   -> Saved/Logs/T4M1/M1S3.par<time>-<k>.log
# Runs the missing Ladder.<config>.Run01..RunNN split across parallel editors (runs already finished in that folder are
# skipped, so a stopped measurement resumes). Configs: M<n>S3 (two humans vs mannequin level n), P<n>S3 (one human + helper
# bot), H3S<n> (human-like mannequin vs survivor bot level n). Extra editor arguments: SIMARGS.
# Watchdog (2026-12-18): an editor whose log has not grown for STALL seconds (default 900) is killed and its missing runs
# are rerun, up to 2 extra passes. The caller makes sure no build runs; other sim editors may run.
. "$(dirname "$0")/Common.sh"
cd "$ROOT" || exit 1
if tasklist | grep -qiE "UnrealBuildTool"; then echo "UBT running, stop"; exit 1; fi
E="$(bash "$TOOLS/FindEditorCmd.sh")"; W=$(cygpath -w "$ROOT/ProjectDFSD.uproject")
P=ProjectProject01.Simulation.BotMatch.Ladder; D="$LOGS/$1"; c=$2; N=${3:-2}; R=${4:-30}; mkdir -p "$D"
STALL=${STALL:-900}
done_runs() { cat "$D"/$c*.log 2>/dev/null | tr -d '\000' | grep -a 'Display: \[BotSim\] Run=Ladder' | grep -av 'Result=Unfinished' | grep -aoE "Run=Ladder\.$c\.Run[0-9]+" | grep -oE '[0-9]+$' | sort -u; }
kill_editor_for() { pwsh -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"Name='UnrealEditor-Cmd.exe'\" | Where-Object { \$_.CommandLine -like '*$1*' } | ForEach-Object { Stop-Process -Id \$_.ProcessId -Force }" > /dev/null 2>&1; }
pass() {
  local Done; Done=$(done_runs); declare -a L; local i=0
  for r in $(seq -f %02g 1 $R); do echo "$Done" | grep -qx "$r" && continue; L[$((i%N))]="${L[$((i%N))]}+$P.$c.Run$r"; i=$((i+1)); done
  [ $i -eq 0 ] && return 1
  local t; t=$(date +%H%M%S)
  for k in $(seq 0 $((N-1))); do
    [ -n "${L[$k]}" ] || continue
    "$E" "$W" -ExecCmds="Automation RunTests ${L[$k]#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -BotSimLimit=2400 ${SIMARGS} -abslog="$(cygpath -w "$D/$c.par$t-$k.log")" > /dev/null 2>&1 &
    sleep 20
  done
  declare -A size since
  while [ -n "$(jobs -rp)" ]; do
    sleep 60
    for f in "$D"/$c.par$t-*.log; do
      [ -f "$f" ] || continue
      s=$(stat -c %s "$f"); now=$(date +%s)
      if [ "${size[$f]}" != "$s" ]; then size[$f]=$s; since[$f]=$now
      elif [ $((now - ${since[$f]})) -ge $STALL ]; then
        kill_editor_for "$(basename "$f")"; echo "$(date +%m-%d\ %H:%M) watchdog: $f did not grow for $STALL s, editor killed"; since[$f]=$now
      fi
    done
  done
  wait
  return 0
}
for attempt in 1 2 3; do pass || break; done
echo "$1/$c $(done_runs | wc -l)/$R"
