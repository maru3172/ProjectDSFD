#!/bin/bash
# 12-26 F9 reorder (user: "각 애들 3단계가 자기들 기준"): level-3 anchors first; P1 and S3 run by f9_queue, which stops at M1 (guard folder). Was: F9 (user: "가랑 다?", "M·P 둘 다", "바로 고치기"): known-body passing for both stand-ins and the survivor bot team. 12-26: only M3 and P3 here (user: "3단계가 ... 맞춰지면 그 3단계로 위 아래랑 상대하면서"): other levels wait until all level-3 cells are on target. 16:2x user: "P1 그만 재고 그거 먼저 해라" -> P1 stopped at 63/120; this queue runs S3, M3, P3.
# Measurement worktree on Fix/BotBalanceF9, 2 editors, 4x. 15 cells x 120 (F9<cell>, b, c, cb). The first cell builds and runs
# the unit tests. Guard: stops if a target folder already exists. Targets: M 80/65/50/35/20, P 85/70/55/40/25, S 90/75/60/45/30.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
Q="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF9 ] || { echo "$(date +%m-%d\ %H:%M) f9 STOP: worktree not on F9" >> "$Q"; exit 1; }
echo "$(date +%m-%d\ %H:%M) start f9b_queue ($(git -C "$W" log --oneline -1 | cut -c1-60))" >> "$Q"
B=no
while read -r cell conf tgt side; do
  [ -z "$cell" ] && continue
  for d in F9$cell F9${cell}b F9${cell}c F9${cell}cb; do [ -e "$G/$d" ] && { echo "$(date +%m-%d\ %H:%M) $cell STOP: $d already exists" >> "$Q"; exit 1; }; done
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PROJ="$W" PAR=2 bash "$T/MeasureCell.sh" F9$cell $B F9$cell:$conf F9${cell}b:$conf F9${cell}c:$conf F9${cell}cb:$conf
  if [ "$(cat "$W/Saved/LadderScripts/job-F9$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell F9 FAILED (see $W/Saved/LadderScripts/job-F9$cell.out)" >> "$Q"; exit 1; fi
  B=no
  echo "$(date +%m-%d\ %H:%M) $cell f9-120 $(PROJ="$W" bash "$T/JudgeCell.sh" F9$cell+F9${cell}c $tgt $tgt $side)" >> "$Q"
done <<'CELLS'
S3 H3S3 60 S
M3 M3S3 50 M
P3 P3S3 55 P
CELLS
echo "$(date +%m-%d\ %H:%M) done f9b_queue" >> "$Q"
