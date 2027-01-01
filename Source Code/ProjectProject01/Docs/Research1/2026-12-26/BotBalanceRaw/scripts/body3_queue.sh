#!/bin/bash
# 12-27 F12: P line again with the helper able to leave when it is alone on a floor. body_queue stops at P2 on the guard folder BXP2.
# Build + unit tests + regressions, then P1/P2 with 3..10 mannequins (BY<cell>, 60) and P4/P5/P3 with their values (F12<cell>, 60).
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
par(){ local f; f=$(pwsh -NoProfile -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)"); [ "${f:-0}" -ge 20 ] && echo 3 || echo 2; }
N=$(grep -n "start body_queue" "$Q" | tail -1 | cut -d: -f1); until tail -n +$N "$Q" | grep -qE "P2 STOP: BXP2|FAILED|done body_queue"; do sleep 20; done
tail -n +$N "$Q" | grep -q "P2 STOP: BXP2" || { say "body3 not started: body_queue ended another way"; exit 1; }
rmdir "$G/BXP2" || { say "body3 STOP: BXP2 not empty"; exit 1; }; [ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF12 ] || { say "body3 STOP: not on F12"; exit 1; }
idle; say "start body3_queue ($(git -C "$W" log --oneline -1 | cut -c1-60))"; PROJ="$W" bash "$T/MeasureCell.sh" F12build yes
[ "$(cat "$W/Saved/LadderScripts/job-F12build.done" 2>/dev/null)" = ok ] || { say "body3 FAILED: build or unit tests (job-F12build.out)"; exit 1; }; say "F12 built, unit tests passed"
E="$(PROJ="$W" bash "$T/FindEditorCmd.sh")"; R="$G/Ladder-Regress-F12.log"; rm -f "$R"
"$E" "$(cygpath -w "$W/ProjectDFSD.uproject")" -ExecCmds="Automation RunTests ProjectProject01.CustomRules+ProjectProject01.Bots.TrustedRoster+ProjectProject01.Review.ForfeitRules; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$R")" >/dev/null 2>&1
say "F12 regressions: $(tr -d '\000' < "$R" | grep -aoE 'Result=\{[A-Za-z]+\}' | sort | uniq -c | tr -s ' ' | tr '\n' ' ')"
while read -r kind cell conf side tgt; do [ -z "$kind" ] && continue; idle; P=$(par)
  if [ "$kind" = explore ]; then a="BY$cell"; X="-BotSimSweep=bodies:3:10"; else a="F12$cell"; X=""; fi; for i in "$a" "${a}b"; do [ -e "$G/$i" ] && { say "$cell STOP: $i already exists"; exit 1; }; done
  PROJ="$W" PAR=$P SIMARGS="$X" bash "$T/MeasureCell.sh" "$a" no "$a:$conf" "${a}b:$conf"; [ "$(cat "$W/Saved/LadderScripts/job-$a.done" 2>/dev/null)" = ok ] || { say "$cell body3 FAILED"; exit 1; }
  if [ "$kind" = explore ]; then say "$cell F12 bodies-60 par$P $(node "$L/sweep_fit.js" "$G" "$a,${a}b" $side $tgt)"; else say "$cell f12-60 par$P $(PROJ="$W" bash "$T/JudgeCell.sh" "$a" $tgt $tgt $side) (value check)"; fi
  say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$a,${a}b" | cut -c1-260)"
done <<'CELLS'
explore P1 P1S3 P 85
check P4 P4S3 P 40
explore P2 P2S3 P 70
check P5 P5S3 P 25
check P3 P3S3 P 55
CELLS
say "done body3_queue"
