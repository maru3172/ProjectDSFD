#!/bin/bash
# 12-20 (user: corrected conditions, 120 games per cell): the 15 balance cells on the build whose balance switches reach
# the bots (H3 parks no body, P = one human + helper, reference stand-ins). F1<cell> = round 1 on the corrected
# conditions with unchanged values: 120 games in four folders of 30 (F1<cell>, F1<cell>b, F1<cell>c, F1<cell>cb),
# judged together with JudgeCell "F1<cell>+F1<cell>c" (it counts <name> and <name>b of each).
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
echo "$(date +%m-%d\ %H:%M) start fifteen_fixed (corrected conditions, 120 games per cell)" >> "$L/queue.log"
while read -r cell conf tgt side; do
  [ -z "$cell" ] && continue
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" F1$cell no F1$cell:$conf F1${cell}b:$conf F1${cell}c:$conf F1${cell}cb:$conf
  echo "$(date +%m-%d\ %H:%M) $cell fixed120 $(bash "$T/JudgeCell.sh" F1$cell+F1${cell}c $tgt $tgt $side)" >> "$L/queue.log"
done <<'CELLS'
M1 M1S3 80 M
M2 M2S3 65 M
M3 M3S3 50 M
M4 M4S3 35 M
M5 M5S3 20 M
P1 P1S3 80 P
P2 P2S3 65 P
P3 P3S3 50 P
P4 P4S3 35 P
P5 P5S3 20 P
S1 H3S1 90 S
S2 H3S2 75 S
S3 H3S3 60 S
S4 H3S4 45 S
S5 H3S5 30 S
CELLS
echo "$(date +%m-%d\ %H:%M) done fifteen_fixed" >> "$L/queue.log"
