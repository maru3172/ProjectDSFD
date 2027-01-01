#!/bin/bash
# 12-27: P line on F12 again after the low-memory stop. Always 2 editors. F12 is already built and tested (03:20). Fresh folders BZ<cell> / F12<cell>.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
[ "$(git -C "$W" log -1 --format=%h --abbrev=8)" = 8b32e521 ] || { say "body4 STOP: not on F12"; exit 1; }
[ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "body4 STOP: source changed"; exit 1; }
idle; say "start body4_queue (F12 8b32e521, 2 editors)"
while read -r kind cell conf side tgt; do [ -z "$kind" ] && continue; idle; P=2
  if [ "$kind" = explore ]; then a="BZ$cell"; X="-BotSimSweep=bodies:3:10"; else a="F12$cell"; X=""; fi; for i in "$a" "${a}b"; do [ -e "$G/$i" ] && { say "$cell STOP: $i already exists"; exit 1; }; done
  PROJ="$W" PAR=$P SIMARGS="$X" bash "$T/MeasureCell.sh" "$a" no "$a:$conf" "${a}b:$conf"; [ "$(cat "$W/Saved/LadderScripts/job-$a.done" 2>/dev/null)" = ok ] || { say "$cell body4 FAILED"; exit 1; }
  if [ "$kind" = explore ]; then say "$cell F12 bodies-60 par$P $(node "$L/sweep_fit.js" "$G" "$a,${a}b" $side $tgt)"; else say "$cell f12-60 par$P $(PROJ="$W" bash "$T/JudgeCell.sh" "$a" $tgt $tgt $side) (value check)"; fi
  say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$a,${a}b" | cut -c1-260)"
done <<'CELLS'
explore P1 P1S3 P 85
check P4 P4S3 P 40
explore P2 P2S3 P 70
check P5 P5S3 P 25
check P3 P3S3 P 55
CELLS
say "done body4_queue"
