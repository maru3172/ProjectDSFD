#!/bin/bash
# 12-31 F17: 120 more for S4 and P4, so that both have 240 games of this build (every cell gets 240, user 12-31).
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"; H="/c/Users/USER/.claude/jobs/f496cd75/tmp"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
free(){ pwsh -NoProfile -Command "[int][math]::Floor([math]::Min((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory,(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory)/1MB)"; }
[ "$(git -C "$W" branch --show-current)" = Fix/BotBalanceF17 ] || { say "final11 STOP: not on F17"; exit 1; }; [ -z "$(git -C "$W" status --short -- Source | grep -v '^??')" ] || { say "final11 STOP: source changed"; exit 1; }
idle; say "start final11_queue"
played(){ cat "$G/$1"/*.log 2>/dev/null | tr -d '\000' | grep -aF "Display: [BotSim] Run=Ladder" | grep -avF "Result=Unfinished" | grep -aoE "Run=Ladder[^ ]+" | sort -u | wc -l; }
B=$(git -C "$W" log -1 --format=%h); run(){ local c=$1 i p f w=0; shift; for i in "$@"; do idle; [ "$(git -C "$W" log -1 --format=%h)" = "$B" ] || { say "final11 STOP: branch moved"; exit 1; }; [ "$(played "$i")" -ge 30 ] && continue
  while f=$(free); [ "${f:-0}" -lt 11 ]; do [ $w = 0 ] && say "   waiting for memory ($f GB free)"; w=1; sleep 60; done; [ "$f" -ge 16 ] && p=2 || p=1; w=0
  PROJ="$W" PAR=$p bash "$T/MeasureCell.sh" "$i" no "$i:$c"; [ "$(cat "$W/Saved/LadderScripts/job-$i.done" 2>/dev/null)" = ok ] || { say "$i final11 FAILED"; exit 1; }; done; }
run H3S4 F17S4d F17S4db F17S4e F17S4eb; say "S4 f17-240 $(PROJ="$W" bash "$T/JudgeCell.sh" F17S4+F17S4c+F17S4d+F17S4e 45 45 S)"
run P4S3 F17P4d F17P4db F17P4e F17P4eb; say "P4 f17-240 $(PROJ="$W" bash "$T/JudgeCell.sh" F17P4+F17P4c+F17P4d+F17P4e 40 40 P)"
say "done final11_queue"
