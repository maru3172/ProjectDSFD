#!/bin/bash
# 12-30 F17 goes on after a short stop at 18:1x: two editors from 16 GB free instead of 18 (user asked). Same build, same folders. Finished games are counted; only missing ones are played.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
free(){ pwsh -NoProfile -Command "[int][math]::Floor([math]::Min((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory,(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory)/1MB)"; }
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF17 ] || { say "final9 STOP: not on F17"; exit 1; }; [ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "final9 STOP: source changed"; exit 1; }
idle; say "start final7 cells again as final9_queue ($(git -C "$W" log --oneline -1 | cut -c1-60)), 2 editors from 16 GB"
played(){ cat "$G/$1"/*.log 2>/dev/null | tr -d '\000' | grep -aF "Display: [BotSim] Run=Ladder" | grep -avF "Result=Unfinished" | grep -aoE "Run=Ladder[^ ]+" | sort -u | wc -l; }
B=$(git -C "$W" log -1 --format=%h); run(){ local c=$1 i p f w=0; shift; for i in "$@"; do idle; [ "$(git -C "$W" log -1 --format=%h)" = "$B" ] || { say "final9 STOP: branch moved"; exit 1; }; [ "$(played "$i")" -ge 30 ] && continue
  while f=$(free); [ "${f:-0}" -lt 11 ]; do [ $w = 0 ] && say "   waiting for memory ($f GB free)"; w=1; sleep 60; done; [ "$f" -ge 16 ] && p=2 || p=1; w=0
  PROJ="$W" PAR=$p bash "$T/MeasureCell.sh" "$i" no "$i:$c"; [ "$(cat "$W/Saved/LadderScripts/job-$i.done" 2>/dev/null)" = ok ] || { say "$i final9 FAILED"; exit 1; }; done; }
MORE=()
while read -r cell conf side tgt old; do [ -z "$cell" ] && continue; f="F17$cell"; if [ -n "$old" ]; then run "$conf" "${f}c" "${f}cb"; j="$old+${f}c"; d="$old,${old}b,${f}c,${f}cb"; else run "$conf" "$f" "${f}b" "${f}c" "${f}cb"; j="$f+${f}c"; d="$f,${f}b,${f}c,${f}cb"; fi
  V="$(PROJ="$W" bash "$T/JudgeCell.sh" "$j" $tgt $tgt $side)"; say "$cell f17-120 $V"; say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$d" | head -1 | cut -c1-260)"
  Z=$(echo "$V" | awk '{for(i=1;i<NF;i++){if($i=="E"&&$(i+1)+0>0)e=$(i+1);if($i=="gap")g=$(i+1)}; print (g<=e)?"ok":(g<=2*e)?"more":"fix"}'); say "   $cell verdict: $Z"
done <<'CELLS'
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
# S4 had no earlier games with 7 mannequins and landed between E and 2E, so its own rule asks for 120 more.
run H3S4 F17S4d F17S4db F17S4e F17S4eb; say "S4 f17-240 $(PROJ="$W" bash "$T/JudgeCell.sh" F17S4+F17S4c+F17S4d+F17S4e 45 45 S)"
say "done final9_queue"
