#!/bin/bash
# 12-27: rule written before the search: slope under 2 SE after 60 games -> 60 more. P4 and P5 again, folders PKP4c PKP5c. Starts when the queue before it is done. Always 2 editors.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
[ "$(git -C "$W" log -1 --format=%h --abbrev=8)" = 8b32e521 ] || { say "body7 STOP: not on F12"; exit 1; }
[ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "body7 STOP: source changed"; exit 1; }
S0=$(grep -c "" "$Q"); until tail -n +$S0 "$Q" | grep -qE "start body6_queue|FAILED|STOP|not started"; do sleep 20; done
N=$(grep -n "start body6_queue" "$Q" | tail -1 | cut -d: -f1); until tail -n +$N "$Q" | grep -qE "FAILED|STOP|done body6_queue"; do sleep 20; done
tail -n +$N "$Q" | grep -q "done body6_queue" || { say "body7 not started: body6 ended another way"; exit 1; }
idle; say "start body7_queue (F12 8b32e521, 2 editors)"
while read -r kind cell conf side tgt lo hi; do [ -z "$kind" ] && continue; idle; P=2
  a="PK${cell}c"; X="-BotSimSweep=park:$lo:$hi"; for i in "$a" "${a}b"; do [ -e "$G/$i" ] && { say "$cell STOP: $i already exists"; exit 1; }; done
  PROJ="$W" PAR=$P SIMARGS="$X" bash "$T/MeasureCell.sh" "$a" no "$a:$conf" "${a}b:$conf"; [ "$(cat "$W/Saved/LadderScripts/job-$a.done" 2>/dev/null)" = ok ] || { say "$cell body7 FAILED"; exit 1; }
  if [ "$kind" = explore ]; then say "$cell F12 park-60 par$P $(node "$L/sweep_fit.js" "$G" "$a,${a}b" $side $tgt)"; else say "$cell f12-60 par$P $(PROJ="$W" bash "$T/JudgeCell.sh" "$a" $tgt $tgt $side) (value check)"; fi
  say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$a,${a}b" | cut -c1-260)"
done <<'CELLS'
explore P4 P4S3 P 40 -1 0.2
explore P5 P5S3 P 25 -1 1
CELLS
say "done body7_queue"
