#!/bin/bash
# 12-26 one-pass sweep (user: "한번에 싸그리 확실히 맞추는 방법"; plan and rules in the balance work log, written before measuring).
# Waits for f9b_queue to finish (P3), then F10 in the measurement worktree: build + unit tests on the first cell, 180 games per
# cell (SW<cell>, b, c, cb, d, db), 2 editors, one sweep value per run; fit line per cell into queue.log.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
Q="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; F="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/sweep_fit.js"
N=$(grep -n "start f9b_queue" "$Q" | tail -1 | cut -d: -f1)
until tail -n +$N "$Q" | grep -qE "done f9b_queue|F9 FAILED|STOP"; do sleep 60; done
tail -n +$N "$Q" | grep -qE "F9 FAILED|STOP" && { echo "$(date +%m-%d\ %H:%M) sw STOP: f9b did not finish cleanly" >> "$Q"; exit 1; }
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF10 ] || { echo "$(date +%m-%d\ %H:%M) sw STOP: worktree not on F10" >> "$Q"; exit 1; }
echo "$(date +%m-%d\ %H:%M) start sw_queue ($(git -C "$W" log --oneline -1 | cut -c1-60))" >> "$Q"
B=yes
while read -r cell conf sweep side tgt; do
  [ -z "$cell" ] && continue
  for s in "" b c cb d db; do [ -e "$G/SW$cell$s" ] && { echo "$(date +%m-%d\ %H:%M) $cell STOP: SW$cell$s already exists" >> "$Q"; exit 1; }; done
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  PROJ="$W" PAR=2 SIMARGS="-BotSimSweep=$sweep" bash "$T/MeasureCell.sh" SW$cell $B SW$cell:$conf SW${cell}b:$conf SW${cell}c:$conf SW${cell}cb:$conf SW${cell}d:$conf SW${cell}db:$conf
  if [ "$(cat "$W/Saved/LadderScripts/job-SW$cell.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $cell SW FAILED (see $W/Saved/LadderScripts/job-SW$cell.out)" >> "$Q"; exit 1; fi
  B=no
  echo "$(date +%m-%d\ %H:%M) $cell sweep $sweep $(node "$F" "$G" SW$cell,SW${cell}b,SW${cell}c,SW${cell}cb,SW${cell}d,SW${cell}db $side $tgt)" >> "$Q"
done <<'CELLS'
S3 H3S3 shoulder:0:0.6 S 60
M3 M3S3 park:-0.3:1 M 50
S1 H3S1 shoulder:0:0.6 S 90
S2 H3S2 shoulder:0:0.6 S 75
S4 H3S4 shoulder:0:0.6 S 45
S5 H3S5 shoulder:0:0.6 S 30
P1 P1S3 attack:1:5 P 85
P2 P2S3 attack:1:5 P 70
P4 P4S3 park:-0.3:1 P 40
P5 P5S3 park:-0.3:1 P 25
CELLS
echo "$(date +%m-%d\ %H:%M) done sw_queue" >> "$Q"
