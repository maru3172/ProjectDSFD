#!/bin/bash
# 12-26 F11 (user: "ㅇㅇ 바꾸자 그렇게 진행해줘"): the number of mannequins as the difficulty lever. Rules in the balance work log.
# After P3 (f9b_queue): build F11 + unit tests + related regressions, then S and P1/P2 with a random count 3..10 (BX<cell>, 60 games),
# and M3/P4/P5 with interpolated parking shares (F11<cell>, 120 games). 3 editors only with 20 GB or more free, else 2.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }
idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
par(){ local f; f=$(pwsh -NoProfile -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)"); [ "${f:-0}" -ge 20 ] && echo 3 || echo 2; }
N=$(grep -n "start f9b_queue" "$Q" | tail -1 | cut -d: -f1)
until tail -n +$N "$Q" | grep -qE "done f9b_queue|F9 FAILED| STOP"; do sleep 30; done
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF11 ] || { say "body STOP: worktree not on F11"; exit 1; }
idle; say "start body_queue ($(git -C "$W" log --oneline -1 | cut -c1-60))"
PROJ="$W" bash "$T/MeasureCell.sh" F11build yes
[ "$(cat "$W/Saved/LadderScripts/job-F11build.done" 2>/dev/null)" = ok ] || { say "body FAILED: build or unit tests (job-F11build.out)"; exit 1; }
say "F11 built, unit tests passed"
E="$(PROJ="$W" bash "$T/FindEditorCmd.sh")"; R="$G/Ladder-Regress-F11.log"; rm -f "$R"
"$E" "$(cygpath -w "$W/ProjectDFSD.uproject")" -ExecCmds="Automation RunTests ProjectProject01.CustomRules+ProjectProject01.Bots.TrustedRoster+ProjectProject01.Review.ForfeitRules; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$R")" >/dev/null 2>&1
say "F11 regressions: $(tr -d '\000' < "$R" | grep -aoE 'Result=\{[A-Za-z]+\}' | sort | uniq -c | tr -s ' ' | tr '\n' ' ') failed: $(tr -d '\000' < "$R" | grep -aoE 'Result=\{Fail\} Name=\{[^}]+\}' | grep -oE 'Name=\{[^}]+' | cut -c7- | tr '\n' ' ')"
while read -r kind cell conf side tgt; do
  [ -z "$kind" ] && continue; idle; P=$(par)
  if [ "$kind" = explore ]; then ids="BX$cell BX${cell}b"; X="-BotSimSweep=bodies:3:10"; else ids="F11$cell F11${cell}b F11${cell}c F11${cell}cb"; X=""; fi
  a=(); for i in $ids; do [ -e "$G/$i" ] && { say "$cell STOP: $i already exists"; exit 1; }; a+=("$i:$conf"); done; set -- $ids
  PROJ="$W" PAR=$P SIMARGS="$X" bash "$T/MeasureCell.sh" "$1" no "${a[@]}"
  [ "$(cat "$W/Saved/LadderScripts/job-$1.done" 2>/dev/null)" = ok ] || { say "$cell body FAILED (job-$1.out)"; exit 1; }
  if [ "$kind" = explore ]; then say "$cell bodies-60 par$P $(node "$L/sweep_fit.js" "$G" "$1,$2" $side $tgt)"
  else say "$cell f11-120 par$P $(PROJ="$W" bash "$T/JudgeCell.sh" "$1+$3" $tgt $tgt $side)"; fi
done <<'CELLS'
explore S5 H3S5 S 30
explore S3 H3S3 S 60
confirm M3 M3S3 M 50
explore P1 P1S3 P 85
explore S4 H3S4 S 45
explore S2 H3S2 S 75
explore S1 H3S1 S 90
explore P2 P2S3 P 70
confirm P4 P4S3 P 40
confirm P5 P5S3 P 25
CELLS
say "done body_queue"
