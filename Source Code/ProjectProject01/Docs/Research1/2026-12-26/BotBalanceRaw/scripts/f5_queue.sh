#!/bin/bash
# 12-25 F5 retune (Claude): 60 games per cell first (F5<cell> + F5<cell>b); within E or exactly on target -> 60 more (F5<cell>c + F5<cell>cb), judge 120.
# The first cell builds and runs the unit tests (MeasureCell build=yes). Corrected conditions (switch fix, reference stand-ins).
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
echo "$(date +%m-%d\ %H:%M) start f5_queue (F5 values, M3 only, 60 then 120)" >> "$L/queue.log"
B=yes
while read -r cell conf tgt side; do
  [ -z "$cell" ] && continue
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" F5$cell $B F5$cell:$conf F5${cell}b:$conf
  if [ "$(cat "$L/job-F5$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell F5 FAILED (see job-F5$cell.out)" >> "$L/queue.log"; exit 1; fi
  B=no
  v=$(bash "$T/JudgeCell.sh" F5$cell $tgt $tgt $side); echo "$(date +%m-%d\ %H:%M) $cell f5-60 $v" >> "$L/queue.log"
  if echo "$v" | grep -qE "within E|in band"; then
    PAR=2 bash "$T/MeasureCell.sh" F5${cell}c no F5${cell}c:$conf F5${cell}cb:$conf
    echo "$(date +%m-%d\ %H:%M) $cell f5-120 $(bash "$T/JudgeCell.sh" F5$cell+F5${cell}c $tgt $tgt $side)" >> "$L/queue.log"
  fi
done <<'CELLS'
M3 M3S3 50 M
CELLS
echo "$(date +%m-%d\ %H:%M) done f5_queue" >> "$L/queue.log"
