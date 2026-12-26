#!/bin/bash
# 12-25 F4 retune (Claude): 60 games per cell first (F4<cell> + F4<cell>b); within E or exactly on target -> 60 more (F4<cell>c + F4<cell>cb), judge 120.
# The first cell builds and runs the unit tests (MeasureCell build=yes). Corrected conditions (switch fix, reference stand-ins).
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
echo "$(date +%m-%d\ %H:%M) start f4_queue (F4 values, 5 cells, 60 then 120)" >> "$L/queue.log"
B=yes
while read -r cell conf tgt side; do
  [ -z "$cell" ] && continue
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" F4$cell $B F4$cell:$conf F4${cell}b:$conf
  if [ "$(cat "$L/job-F4$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell F4 FAILED (see job-F4$cell.out)" >> "$L/queue.log"; exit 1; fi
  B=no
  v=$(bash "$T/JudgeCell.sh" F4$cell $tgt $tgt $side); echo "$(date +%m-%d\ %H:%M) $cell f4-60 $v" >> "$L/queue.log"
  if echo "$v" | grep -qE "within E|in band"; then
    PAR=2 bash "$T/MeasureCell.sh" F4${cell}c no F4${cell}c:$conf F4${cell}cb:$conf
    echo "$(date +%m-%d\ %H:%M) $cell f4-120 $(bash "$T/JudgeCell.sh" F4$cell+F4${cell}c $tgt $tgt $side)" >> "$L/queue.log"
  fi
done <<'CELLS'
M3 M3S3 50 M
M5 M5S3 20 M
S1 H3S1 90 S
S2 H3S2 75 S
S3 H3S3 60 S
CELLS
echo "$(date +%m-%d\ %H:%M) done f4_queue" >> "$L/queue.log"
