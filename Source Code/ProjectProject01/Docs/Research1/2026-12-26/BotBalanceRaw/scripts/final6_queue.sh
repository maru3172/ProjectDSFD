#!/bin/bash
# 12-30 F17: last check. Newest main (performance work, 60 fps default) plus the balance values, S4 with 7 mannequins. All 15 cells, 120 fresh games each on this one build.
# Judged afterwards by the rules written on 12-30 13:33 (pooled with earlier games of the same value); nothing is retuned from here.
# Folders of 30 games each. Before every folder: 17 GB free -> 2 editors, 9 GB -> 1 editor, less -> wait. A folder is never reused.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
free(){ pwsh -NoProfile -Command "[int][math]::Floor([math]::Min((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory,(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory)/1MB)"; }
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF17 ] || { say "final6 STOP: not on F17"; exit 1; }; [ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "final6 STOP: source changed"; exit 1; }
idle; say "start final6_queue ($(git -C "$W" log --oneline -1 | cut -c1-60))"; PROJ="$W" bash "$T/MeasureCell.sh" F17build yes
# All checks that touch this code, drawn off screen, before a day of games.
for i in 1 2; do C=$(grep -m1 -aoE "Automation RunTests [A-Za-z0-9_.+]+" "$W/Saved/Logs/Regress-BodyStepsRendered$i.log"); idle; "/c/Program Files/Epic Games/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "C:/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01/ProjectDFSD.uproject" -unattended -nop4 -nosplash -nosound -RenderOffscreen "-abslog=C:/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01/Saved/Logs/Regress-F17-$i.log" "-UserDir=C:/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01/Saved/RegressUser" "-ExecCmds=$C;Quit" -TestExit="Automation Test Queue Empty" > /dev/null 2>&1; done
P=$(cat "$W"/Saved/Logs/Regress-F17-[12].log | tr -d '\000' | grep -a "Test Completed. Result=" | grep -v "\[log\]"); say "F17 checks: $(echo "$P" | grep -c "{Success}") passed, $(echo "$P" | grep -vc "{Success}") not"; [ "$(echo "$P" | grep -c "{Success}")" -ge 58 ] && [ "$(echo "$P" | grep -vc "{Success}")" = 0 ] || { say "final6 FAILED: checks"; exit 1; }; rm -rf "/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01/Saved/RegressUser"
[ "$(cat "$W/Saved/LadderScripts/job-F17build.done" 2>/dev/null)" = ok ] || { say "final6 FAILED: build or unit tests (job-F17build.out)"; exit 1; }; say "F17 built, unit tests passed"
B=$(git -C "$W" log -1 --format=%h); run(){ local c=$1 i p f w=0; shift; for i in "$@"; do idle; [ "$(git -C "$W" log -1 --format=%h)" = "$B" ] || { say "final6 STOP: branch moved"; exit 1; }; [ -e "$G/$i" ] && { say "final6 STOP: $i already exists"; exit 1; }
  while f=$(free); [ "${f:-0}" -lt 11 ]; do [ $w = 0 ] && say "   waiting for memory ($f GB free)"; w=1; sleep 60; done; [ "$f" -ge 18 ] && p=2 || p=1; w=0
  PROJ="$W" PAR=$p bash "$T/MeasureCell.sh" "$i" no "$i:$c"; [ "$(cat "$W/Saved/LadderScripts/job-$i.done" 2>/dev/null)" = ok ] || { say "$i final6 FAILED"; exit 1; }; done; }
MORE=()
while read -r cell conf side tgt old; do [ -z "$cell" ] && continue; f="F17$cell"; if [ -n "$old" ]; then run "$conf" "${f}c" "${f}cb"; j="$old+${f}c"; d="$old,${old}b,${f}c,${f}cb"; else run "$conf" "$f" "${f}b" "${f}c" "${f}cb"; j="$f+${f}c"; d="$f,${f}b,${f}c,${f}cb"; fi
  V="$(PROJ="$W" bash "$T/JudgeCell.sh" "$j" $tgt $tgt $side)"; say "$cell f17-120 $V"; say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$d" | head -1 | cut -c1-260)"
  Z=$(echo "$V" | awk '{for(i=1;i<NF;i++){if($i=="E"&&$(i+1)+0>0)e=$(i+1);if($i=="gap")g=$(i+1)}; print (g<=e)?"ok":(g<=2*e)?"more":"fix"}'); say "   $cell verdict: $Z"
done <<'CELLS'
S4 H3S4 S 45
P1 P1S3 P 85
M1 M1S3 M 80
S1 H3S1 S 90
P2 P2S3 P 70
M2 M2S3 M 65
S2 H3S2 S 75
P3 P3S3 P 55
M3 M3S3 M 50
S3 H3S3 S 60
P4 P4S3 P 40
M4 M4S3 M 35
P5 P5S3 P 25
M5 M5S3 M 20
S5 H3S5 S 30
CELLS
say "done final6_queue"
