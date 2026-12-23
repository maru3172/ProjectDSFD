# 12-18 resume 6: queue102 paused after S3 so the partner re-measurement vs TwoStage finishes before 11:30 (user); S4-S5 follow.
# 12-18 targets changed by the user: single values M/P 80 65 50 35 20, S 90 75 60 45 30, pass when |rate - target| <= E for that game count (verdict lo = hi = target).
# 12-18 resume 5: queue101 stopped for the partner no-look-back check and the chase comparison; starts by itself when the chase runs finish.
# 12-17 resume 4: queue100 stopped by user for the partner 120-run comparison (P1 done); P2 had partial runs.
# 12-17 resume 3: queue99 stopped by user so PRs #78 #79 #81 could merge first (M4 M5 done); P1 had partial runs.
# 12-17 resume 2: queue98 stopped by user so PR build checks could run first (M3 done); M4 had partial runs.
# 12-17 resume: queue97 stopped when the session ended after M2 (M3 had 18 of 30 runs); same plan, no rebuild.
# 12-17: 120-game confirmation for all 15 cells (user "일단 시작해줘 120판"). Same values, next R number per cell,
# 60 games each (ID + IDb, 30 runs each, 2 editors), judged alone (UE 5.9 only) and with the confirming run (120).
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
G="/c/Program Files/GitHub CLI/gh.exe"
# Wait until no Unreal build check runs on GitHub (this PC is a build runner) and no compiler/editor runs here.
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
quiet(){ until [ "$(ciopen)" = "0" ]; do sleep 60; done; for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done; sleep 20; done; }
echo "$(date +%m-%d\ %H:%M) start queue103 (resume after partner re-measurement, S4-S5)" >> "$L/queue.log"
# 12-18 11:2x: wait while hold-queue103 exists (partner tuning decision may need a build and the editors first).
while [ -e "$L/hold-queue103" ]; do sleep 30; done
first=no
while read -r cell id conf lo hi side; do
  [ -z "$cell" ] && continue
  quiet
  PAR=2 bash "$L/job2.sh" "$id" "$first" "$id:$conf" "${id}b:$conf"
  first=no
  if [ "$(cat "$L/job-$id.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $id FAILED: $(tail -3 "$L/job-$id.out" | tr '\n' ' ')" >> "$L/queue.log"; continue; fi
  bash "$L/verdict.sh" "$id" "$lo" "$hi" "$side" > "$L/$id.result"; date >> "$L/$id.result"
  bash "$L/verdict.sh" "$(cat "$L/confirm-$cell.id")+$id" "$lo" "$hi" "$side" > "$L/$(cat "$L/confirm-$cell.id")+$id.result"; date >> "$L/$(cat "$L/confirm-$cell.id")+$id.result"
  echo "$(date +%m-%d\ %H:%M) $cell 60(5.9) $(head -1 "$L/$id.result") | 120 $(head -1 "$L/$(cat "$L/confirm-$cell.id")+$id.result")" >> "$L/queue.log"
done <<'CELLS'
S4 R4S4 H3S4 45 45 S
S5 R5S5 H3S5 30 30 S
CELLS
echo "$(date +%m-%d\ %H:%M) done queue103" >> "$L/queue.log"
