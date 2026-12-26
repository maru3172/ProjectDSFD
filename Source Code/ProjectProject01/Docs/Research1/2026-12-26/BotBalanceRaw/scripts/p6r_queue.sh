#!/bin/bash
# 12-25 23:2x resume of p6_queue after the low-memory stop (user: "2개 4배속. P만 먼저"): F6 build, 2 editors, default 4x.
# P2 resumes its own folders (G6P2/G6P2b finished today on this build; the ladder skips finished runs). P3-P5 keep the
# folder-exists guard. Judged against the 12-25 P targets 85/70/55/40/25.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
G="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs"
echo "$(date +%m-%d\ %H:%M) start p6r_queue (resume P2-P5 on the F6 build, 2 editors, new P targets)" >> "$L/queue.log"
while read -r cell conf tgt side resume; do
  [ -z "$cell" ] && continue
  if [ "$resume" != resume ]; then for d in G6$cell G6${cell}b G6${cell}c G6${cell}cb; do [ -e "$G/$d" ] && { echo "$(date +%m-%d\ %H:%M) $cell STOP: $d already exists" >> "$L/queue.log"; exit 1; }; done; fi
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PAR=2 bash "$T/MeasureCell.sh" G6$cell no G6$cell:$conf G6${cell}b:$conf G6${cell}c:$conf G6${cell}cb:$conf
  if [ "$(cat "$L/job-G6$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell G6 FAILED (see job-G6$cell.out)" >> "$L/queue.log"; exit 1; fi
  echo "$(date +%m-%d\ %H:%M) $cell g6-120 $(bash "$T/JudgeCell.sh" G6$cell+G6${cell}c $tgt $tgt $side)" >> "$L/queue.log"
done <<'CELLS'
P2 P2S3 70 P resume
P3 P3S3 55 P
P4 P4S3 40 P
P5 P5S3 25 P
CELLS
echo "$(date +%m-%d\ %H:%M) done p6r_queue" >> "$L/queue.log"
