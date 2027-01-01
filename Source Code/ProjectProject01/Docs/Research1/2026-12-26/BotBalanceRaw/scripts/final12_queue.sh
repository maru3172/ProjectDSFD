#!/bin/bash
# 12-31 F18 (b57cfc8d): the five missed cells with new values, 240 games each, the same conditions as every other cell.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
free(){ pwsh -NoProfile -Command "[int][math]::Floor([math]::Min((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory,(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory)/1MB)"; }
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF18 ] || { say "final12 STOP: not on F18"; exit 1; }; [ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "final12 STOP: source changed"; exit 1; }
idle; say "start final12_queue"
played(){ cat "$G/$1"/*.log 2>/dev/null | tr -d '\000' | grep -aF "Display: [BotSim] Run=Ladder" | grep -avF "Result=Unfinished" | grep -aoE "Run=Ladder[^ ]+" | sort -u | wc -l; }
B=$(git -C "$W" log -1 --format=%h); run(){ local c=$1 i p f w=0; shift; for i in "$@"; do idle; [ "$(git -C "$W" log -1 --format=%h)" = "$B" ] || { say "final12 STOP: branch moved"; exit 1; }; [ "$(played "$i")" -ge 30 ] && continue
  while f=$(free); [ "${f:-0}" -lt 11 ]; do [ $w = 0 ] && say "   waiting for memory ($f GB free)"; w=1; sleep 60; done; [ "$f" -ge 16 ] && p=2 || p=1; w=0
  PROJ="$W" PAR=$p bash "$T/MeasureCell.sh" "$i" no "$i:$c"; [ "$(cat "$W/Saved/LadderScripts/job-$i.done" 2>/dev/null)" = ok ] || { say "$i final12 FAILED"; exit 1; }; done; }
while read -r cell conf side tgt; do [ -z "$cell" ] && continue; f="F18$cell"; run "$conf" "$f" "${f}b" "${f}c" "${f}cb" "${f}d" "${f}db" "${f}e" "${f}eb"
  say "$cell f18-240 $(PROJ="$W" bash "$T/JudgeCell.sh" "$f+${f}c+${f}d+${f}e" $tgt $tgt $side)"
  say "   $(node "$H/losses.js" "$cell losses" "$(cygpath -m "$G")" "$f,${f}b,${f}c,${f}cb,${f}d,${f}db,${f}e,${f}eb" | head -1 | cut -c1-260)"
done <<'CELLS'
P5 P5S3 P 25
S4 H3S4 S 45
M2 M2S3 M 65
S5 H3S5 S 30
P3 P3S3 P 55
CELLS
say "done final12_queue"
