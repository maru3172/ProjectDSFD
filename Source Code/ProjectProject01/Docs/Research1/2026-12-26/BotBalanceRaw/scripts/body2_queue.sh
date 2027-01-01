#!/bin/bash
# 12-26 P4/P5: 60 games now (value check only) instead of 120; the final 15-cell check measures 120 on the merged code anyway.
# body_queue stops at P4 on the empty guard folder F11P4; this removes it and goes on.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; Q="$L/queue.log"; T="$W/Tools/BalanceLadder"; G="$W/Saved/Logs"
say(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }; idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 15; done; }
par(){ local f; f=$(pwsh -NoProfile -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)"); [ "${f:-0}" -ge 20 ] && echo 3 || echo 2; }
N=$(grep -n "start body_queue" "$Q" | tail -1 | cut -d: -f1); until tail -n +$N "$Q" | grep -qE "P4 STOP: F11P4|FAILED|done body_queue"; do sleep 20; done
tail -n +$N "$Q" | grep -q "P4 STOP: F11P4" || { say "body2 not started: body_queue ended another way"; exit 1; }
rmdir "$G/F11P4" || { say "body2 STOP: F11P4 not empty"; exit 1; }; say "start body2_queue (P4, P5 at 60 games: value check only)"
while read -r cell conf side tgt; do [ -z "$cell" ] && continue; idle; P=$(par)
  PROJ="$W" PAR=$P bash "$T/MeasureCell.sh" "F11$cell" no "F11$cell:$conf" "F11${cell}b:$conf"
  [ "$(cat "$W/Saved/LadderScripts/job-F11$cell.done" 2>/dev/null)" = ok ] || { say "$cell body2 FAILED"; exit 1; }
  say "$cell f11-60 par$P $(PROJ="$W" bash "$T/JudgeCell.sh" "F11$cell" $tgt $tgt $side) (value check, not a verdict)"
done <<'CELLS'
P4 P4S3 P 40
P5 P5S3 P 25
CELLS
say "done body2_queue"
