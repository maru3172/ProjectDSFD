#!/bin/bash
# 12-27 F14: final check goes on after the low-memory stop. Same code as F13 except P4 (-.6) and S5 (4 bodies), so F13 results of other cells stay valid.
# Folders of 30 games each. Before every folder: 17 GB free -> 2 editors, 9 GB -> 1 editor, less -> wait. A folder is never reused.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
free(){ pwsh -NoProfile -Command "[int][math]::Floor([math]::Min((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory,(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory)/1MB)"; }
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF14 ] || { say "final2 STOP: not on F14"; exit 1; }; [ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "final2 STOP: source changed"; exit 1; }
idle; say "start final2_queue ($(git -C "$W" log --oneline -1 | cut -c1-60))"; PROJ="$W" bash "$T/MeasureCell.sh" F14build yes
[ "$(cat "$W/Saved/LadderScripts/job-F14build.done" 2>/dev/null)" = ok ] || { say "final2 FAILED: build or unit tests (job-F14build.out)"; exit 1; }; say "F14 built, unit tests passed"
B=$(git -C "$W" log -1 --format=%h); run(){ local c=$1 i p f w=0; shift; for i in "$@"; do idle; [ "$(git -C "$W" log -1 --format=%h)" = "$B" ] || { say "final2 STOP: branch moved"; exit 1; }; [ -e "$G/$i" ] && { say "final2 STOP: $i already exists"; exit 1; }
  while f=$(free); [ "${f:-0}" -lt 9 ]; do [ $w = 0 ] && say "   waiting for memory ($f GB free)"; w=1; sleep 60; done; [ "$f" -ge 17 ] && p=2 || p=1; w=0
  PROJ="$W" PAR=$p bash "$T/MeasureCell.sh" "$i" no "$i:$c"; [ "$(cat "$W/Saved/LadderScripts/job-$i.done" 2>/dev/null)" = ok ] || { say "$i final2 FAILED"; exit 1; }; done; }
MORE=()
while read -r cell conf side tgt old; do [ -z "$cell" ] && continue; f="F14$cell"; if [ -n "$old" ]; then run "$conf" "${f}c" "${f}cb"; j="$old+${f}c"; d="$old,${old}b,${f}c,${f}cb"; else run "$conf" "$f" "${f}b" "${f}c" "${f}cb"; j="$f+${f}c"; d="$f,${f}b,${f}c,${f}cb"; fi
  V="$(PROJ="$W" bash "$T/JudgeCell.sh" "$j" $tgt $tgt $side)"; say "$cell f14-120 $V"; say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$d" | head -1 | cut -c1-260)"
  Z=$(echo "$V" | awk '{for(i=1;i<NF;i++){if($i=="E"&&$(i+1)+0>0)e=$(i+1);if($i=="gap")g=$(i+1)}; print (g<=e)?"ok":(g<=2*e)?"more":"fix"}'); say "   $cell verdict: $Z"; [ "$Z" = more ] && MORE+=("$cell $conf $side $tgt $j")
done <<'CELLS'
P1 P1S3 P 85 F13P1
P4 P4S3 P 40
S5 H3S5 S 30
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
say "final2 first pass done, 120 more for: $(printf '%s; ' "${MORE[@]}")"
for m in "${MORE[@]}"; do read -r cell conf side tgt j <<< "$m"; f="F14$cell"; run "$conf" "${f}d" "${f}db" "${f}e" "${f}eb"; say "$cell f14-240 $(PROJ="$W" bash "$T/JudgeCell.sh" "$j+${f}d+${f}e" $tgt $tgt $side)"; done
say "done final2_queue"
