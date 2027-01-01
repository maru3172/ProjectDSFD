#!/bin/bash
# 12-27 F13: final check. Latest main + all values, one build. Build + unit tests + regressions, then all 15 cells at 120 games (F13<cell>, b, c, cb).
# Rule written before: gap <= E pass; E < gap <= 2E -> 120 more, judged on 240 (F13<cell>d, db, e, eb); > 2E -> retune. Always 2 editors.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF13 ] || { say "final STOP: not on F13"; exit 1; }; [ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "final STOP: source changed"; exit 1; }
idle; say "start final_queue ($(git -C "$W" log --oneline -1 | cut -c1-60))"; PROJ="$W" bash "$T/MeasureCell.sh" F13build yes
[ "$(cat "$W/Saved/LadderScripts/job-F13build.done" 2>/dev/null)" = ok ] || { say "final FAILED: build or unit tests (job-F13build.out)"; exit 1; }; say "F13 built, unit tests passed"
E="$(PROJ="$W" bash "$T/FindEditorCmd.sh")"; R="$G/Ladder-Regress-F13.log"; rm -f "$R"
"$E" "$(cygpath -w "$W/ProjectDFSD.uproject")" -ExecCmds="Automation RunTests ProjectProject01.CustomRules+ProjectProject01.Bots.TrustedRoster+ProjectProject01.Review.ForfeitRules; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$R")" >/dev/null 2>&1
X=$(tr -d '\000' < "$R" | grep -aoE 'Result=\{[A-Za-z]+\}' | sort | uniq -c | tr -s ' ' | tr '\n' ' '); say "F13 regressions: $X"; echo "$X" | grep -q "Fail" && { say "final FAILED: regressions"; exit 1; }
B=$(git -C "$W" log -1 --format=%h); run(){ idle; [ "$(git -C "$W" log -1 --format=%h)" = "$B" ] || { say "final STOP: branch moved"; exit 1; }; local n=$1 c=$2; shift 2; local a=(); for i in "$@"; do [ -e "$G/$i" ] && { say "final STOP: $i already exists"; exit 1; }; a+=("$i:$c"); done
  PROJ="$W" PAR=2 bash "$T/MeasureCell.sh" "$n" no "${a[@]}"; [ "$(cat "$W/Saved/LadderScripts/job-$n.done" 2>/dev/null)" = ok ] || { say "$n final FAILED"; exit 1; }; }
MORE=()
while read -r cell conf side tgt; do [ -z "$cell" ] && continue; f="F13$cell"; run "$f" "$conf" "$f" "${f}b" "${f}c" "${f}cb"; V="$(PROJ="$W" bash "$T/JudgeCell.sh" "$f+${f}c" $tgt $tgt $side)"; say "$cell f13-120 $V"
  say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$f,${f}b,${f}c,${f}cb" | head -1 | cut -c1-260)"
  Z=$(echo "$V" | awk '{for(i=1;i<NF;i++){if($i=="E"&&$(i+1)+0>0)e=$(i+1);if($i=="gap")g=$(i+1)}; print (g<=e)?"ok":(g<=2*e)?"more":"fix"}'); say "   $cell verdict: $Z"; [ "$Z" = more ] && MORE+=("$cell $conf $side $tgt")
done <<'CELLS'
P4 P4S3 P 40
S5 H3S5 S 30
P1 P1S3 P 85
P2 P2S3 P 70
S3 H3S3 S 60
P3 P3S3 P 55
S1 H3S1 S 90
S2 H3S2 S 75
S4 H3S4 S 45
P5 P5S3 P 25
M3 M3S3 M 50
M1 M1S3 M 80
M2 M2S3 M 65
M4 M4S3 M 35
M5 M5S3 M 20
CELLS
say "final first pass done, 120 more for: $(printf '%s; ' "${MORE[@]}")"
for m in "${MORE[@]}"; do read -r cell conf side tgt <<< "$m"; f="F13$cell"; run "${f}d" "$conf" "${f}d" "${f}db" "${f}e" "${f}eb"; say "$cell f13-240 $(PROJ="$W" bash "$T/JudgeCell.sh" "$f+${f}c+${f}d+${f}e" $tgt $tgt $side)"; done
say "done final_queue"
