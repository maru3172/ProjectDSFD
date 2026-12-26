#!/bin/bash
# 12-25 (Claude): 60 more games for S1-S5 with the F5 build, judged on 120. Replaces r5_queue.sh for these cells: R5S1/R5S2/
# R5S3/R5S5 were old folders from 12-10~12-18, so the ladder skipped them as finished and the judge mixed old games in.
# Guard: stops before measuring if a target folder already exists.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
G="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs"
echo "$(date +%m-%d\ %H:%M) start z25_queue (60 more for S1-S5, judge 120)" >> "$L/queue.log"
while read -r cell conf prior tgt side; do
  [ -z "$cell" ] && continue
  for d in Z25$cell Z25${cell}b; do [ -e "$G/$d" ] && { echo "$(date +%m-%d\ %H:%M) $cell STOP: $d already exists" >> "$L/queue.log"; exit 1; }; done
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" Z25$cell no Z25$cell:$conf Z25${cell}b:$conf
  if [ "$(cat "$L/job-Z25$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell Z25 FAILED (see job-Z25$cell.out)" >> "$L/queue.log"; exit 1; fi
  echo "$(date +%m-%d\ %H:%M) $cell z25-120 $(bash "$T/JudgeCell.sh" $prior+Z25$cell $tgt $tgt $side)" >> "$L/queue.log"
done <<'CELLS'
S1 H3S1 F4S1 90 S
S2 H3S2 F4S2 75 S
S3 H3S3 F4S3 60 S
S4 H3S4 F2S4 45 S
S5 H3S5 F2S5 30 S
CELLS
echo "$(date +%m-%d\ %H:%M) done z25_queue" >> "$L/queue.log"
