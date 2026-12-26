#!/bin/bash
# 12-25 F6 P part (Claude, from g6_queue.sh after the S fix looked harmful at S3): behaviour fixes (P stand-in bump guard, S survivor hearing while watching). Every S and P cell measured for 120
# games at once (30 x 4: G6<cell>, G6<cell>b, G6<cell>c, G6<cell>cb), judged on 120. The first cell builds and runs the unit tests.
# Guard: stops before measuring if a target folder already exists (12-25: reused R5 names mixed in old games).
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
G="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs"
echo "$(date +%m-%d\ %H:%M) start p6_queue (F6 build, P1-P5 only, 120 each; S waits for the second S fix)" >> "$L/queue.log"
B=no
while read -r cell conf tgt side; do
  [ -z "$cell" ] && continue
  for d in G6$cell G6${cell}b G6${cell}c G6${cell}cb; do [ -e "$G/$d" ] && { echo "$(date +%m-%d\ %H:%M) $cell STOP: $d already exists" >> "$L/queue.log"; exit 1; }; done
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" G6$cell $B G6$cell:$conf G6${cell}b:$conf G6${cell}c:$conf G6${cell}cb:$conf
  if [ "$(cat "$L/job-G6$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell G6 FAILED (see job-G6$cell.out)" >> "$L/queue.log"; exit 1; fi
  B=no
  echo "$(date +%m-%d\ %H:%M) $cell g6-120 $(bash "$T/JudgeCell.sh" G6$cell+G6${cell}c $tgt $tgt $side)" >> "$L/queue.log"
done <<'CELLS'
P1 P1S3 80 P
P2 P2S3 65 P
P3 P3S3 50 P
P4 P4S3 35 P
P5 P5S3 20 P
CELLS
echo "$(date +%m-%d\ %H:%M) done p6_queue" >> "$L/queue.log"
