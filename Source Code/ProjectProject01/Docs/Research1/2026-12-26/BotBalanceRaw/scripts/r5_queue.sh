#!/bin/bash
# 12-25 (Claude): the 12-18 rule says a retuned cell is measured for 120 games, but F2-F5 stopped at 60 when the first 60
# were out of band. These eight cells get 60 more games with the same values (F5 build) and are judged on 120.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
echo "$(date +%m-%d\ %H:%M) start r5_queue (60 more for 8 cells, judge 120)" >> "$L/queue.log"
while read -r cell conf prior tgt side; do
  [ -z "$cell" ] && continue
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" R5$cell no R5$cell:$conf R5${cell}b:$conf
  if [ "$(cat "$L/job-R5$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell R5 FAILED (see job-R5$cell.out)" >> "$L/queue.log"; exit 1; fi
  echo "$(date +%m-%d\ %H:%M) $cell r5-120 $(bash "$T/JudgeCell.sh" $prior+R5$cell $tgt $tgt $side)" >> "$L/queue.log"
done <<'CELLS'
M3 M3S3 F5M3 50 M
P1 P1S3 F2P1 80 P
P2 P2S3 F2P2 65 P
S1 H3S1 F4S1 90 S
S2 H3S2 F4S2 75 S
S3 H3S3 F4S3 60 S
S4 H3S4 F2S4 45 S
S5 H3S5 F2S5 30 S
CELLS
echo "$(date +%m-%d\ %H:%M) done r5_queue" >> "$L/queue.log"
