#!/bin/bash
# 12-29 F15: goes on after the pause of 12-28 22:08. Same code as F14 except M1 M4 S3 S5, so the F14 games of the other cells stay valid. First M5 and the retuned cells, then 120 more for the cells kept open.
# Folders of 30 games each. Before every folder: 17 GB free -> 2 editors, 9 GB -> 1 editor, less -> wait. A folder is never reused.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
free(){ pwsh -NoProfile -Command "[int][math]::Floor([math]::Min((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory,(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory)/1MB)"; }
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF15 ] || { say "final3 STOP: not on F15"; exit 1; }; [ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "final3 STOP: source changed"; exit 1; }
idle; say "start final3_queue ($(git -C "$W" log --oneline -1 | cut -c1-60))"; PROJ="$W" bash "$T/MeasureCell.sh" F15build yes
[ "$(cat "$W/Saved/LadderScripts/job-F15build.done" 2>/dev/null)" = ok ] || { say "final3 FAILED: build or unit tests (job-F15build.out)"; exit 1; }; say "F15 built, unit tests passed"
B=$(git -C "$W" log -1 --format=%h); run(){ local c=$1 i p f w=0; shift; for i in "$@"; do idle; [ "$(git -C "$W" log -1 --format=%h)" = "$B" ] || { say "final3 STOP: branch moved"; exit 1; }; [ -e "$G/$i" ] && { say "final3 STOP: $i already exists"; exit 1; }
  while f=$(free); [ "${f:-0}" -lt 11 ]; do [ $w = 0 ] && say "   waiting for memory ($f GB free)"; w=1; sleep 60; done; [ "$f" -ge 18 ] && p=2 || p=1; w=0
  PROJ="$W" PAR=$p bash "$T/MeasureCell.sh" "$i" no "$i:$c"; [ "$(cat "$W/Saved/LadderScripts/job-$i.done" 2>/dev/null)" = ok ] || { say "$i final3 FAILED"; exit 1; }; done; }
MORE=("P2 P2S3 P 70 F14P2+F14P2c" "P4 P4S3 P 40 F14P4+F14P4c" "S1 H3S1 S 90 F14S1+F14S1c" "S4 H3S4 S 45 F14S4+F14S4c")
while read -r cell conf side tgt old; do [ -z "$cell" ] && continue; f="F15$cell"; if [ -n "$old" ]; then run "$conf" "${f}c" "${f}cb"; j="$old+${f}c"; d="$old,${old}b,${f}c,${f}cb"; else run "$conf" "$f" "${f}b" "${f}c" "${f}cb"; j="$f+${f}c"; d="$f,${f}b,${f}c,${f}cb"; fi
  V="$(PROJ="$W" bash "$T/JudgeCell.sh" "$j" $tgt $tgt $side)"; say "$cell f15-120 $V"; say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$d" | head -1 | cut -c1-260)"
  Z=$(echo "$V" | awk '{for(i=1;i<NF;i++){if($i=="E"&&$(i+1)+0>0)e=$(i+1);if($i=="gap")g=$(i+1)}; print (g<=e)?"ok":(g<=2*e)?"more":"fix"}'); say "   $cell verdict: $Z"; [ "$Z" = more ] && MORE+=("$cell $conf $side $tgt $j")
done <<'CELLS'
M5 M5S3 M 20 F14M5
M4 M4S3 M 35
M1 M1S3 M 80
S5 H3S5 S 30
S3 H3S3 S 60
CELLS
say "final3 first pass done, 120 more for: $(printf '%s; ' "${MORE[@]}")"
for m in "${MORE[@]}"; do read -r cell conf side tgt j <<< "$m"; f="F15$cell"; run "$conf" "${f}d" "${f}db" "${f}e" "${f}eb"; say "$cell f15-240 $(PROJ="$W" bash "$T/JudgeCell.sh" "$j+${f}d+${f}e" $tgt $tgt $side)"; done
say "done final3_queue"
