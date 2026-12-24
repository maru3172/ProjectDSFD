#!/bin/bash
# 12-23 F2 retune (Claude): 60 games per cell first (F2<cell> + F2<cell>b); within E -> 60 more (F2<cell>c + F2<cell>cb) and judge 120.
# The first cell builds and runs the unit tests (MeasureCell build=yes). Corrected conditions (switch fix, reference stand-ins).
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
echo "$(date +%m-%d\ %H:%M) start f2_queue (F2 values, 60 then 120)" >> "$L/queue.log"
B=yes
while read -r cell conf tgt side; do
  [ -z "$cell" ] && continue
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" F2$cell $B F2$cell:$conf F2${cell}b:$conf
  if [ "$(cat "$L/job-F2$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell F2 FAILED (see job-F2$cell.out)" >> "$L/queue.log"; exit 1; fi
  B=no
  v=$(bash "$T/JudgeCell.sh" F2$cell $tgt $tgt $side); echo "$(date +%m-%d\ %H:%M) $cell f2-60 $v" >> "$L/queue.log"
  if echo "$v" | grep -q "within E"; then
    PAR=2 bash "$T/MeasureCell.sh" F2${cell}c no F2${cell}c:$conf F2${cell}cb:$conf
    echo "$(date +%m-%d\ %H:%M) $cell f2-120 $(bash "$T/JudgeCell.sh" F2$cell+F2${cell}c $tgt $tgt $side)" >> "$L/queue.log"
  fi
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
echo "$(date +%m-%d\ %H:%M) done f2_queue" >> "$L/queue.log"
