#!/bin/bash
# 12-24 (Claude): f2_queue.sh measures the second 60 games only when JudgeCell says "within E". A first 60 that lands exactly on
# the target says "in band -> confirmed" and was skipped (M4 at 05:24). The confirm rule needs 120 games judged together, so after
# f2_queue.sh ends, measure 60 more for every such cell and judge 120, like f2_queue.sh does for "within E".
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
until grep -qE "done f2_queue|F2 FAILED" "$L/queue.log"; do sleep 60; done
grep -q "F2 FAILED" "$L/queue.log" && { echo "$(date +%m-%d\ %H:%M) f2_followup not run: f2_queue failed" >> "$L/queue.log"; exit 1; }
echo "$(date +%m-%d\ %H:%M) start f2_followup (second 60 for cells whose first 60 was exactly on target)" >> "$L/queue.log"
while read -r cell conf tgt side; do
  [ -z "$cell" ] && continue
  grep -q " $cell f2-60 .*in band -> confirmed" "$L/queue.log" || continue
  grep -q " $cell f2-120 " "$L/queue.log" && continue
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" F2${cell}c no F2${cell}c:$conf F2${cell}cb:$conf
  echo "$(date +%m-%d\ %H:%M) $cell f2-120 $(bash "$T/JudgeCell.sh" F2$cell+F2${cell}c $tgt $tgt $side)" >> "$L/queue.log"
done <<'CELLS'
M2 M2S3 65 M
M3 M3S3 50 M
M4 M4S3 35 M
M5 M5S3 20 M
P1 P1S3 80 P
P2 P2S3 65 P
P4 P4S3 35 P
P5 P5S3 20 P
S1 H3S1 90 S
S2 H3S2 75 S
S3 H3S3 60 S
S4 H3S4 45 S
S5 H3S5 30 S
CELLS
echo "$(date +%m-%d\ %H:%M) done f2_followup" >> "$L/queue.log"
