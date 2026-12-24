# 12-10: first tuning round after the cell/line split (8 cells changed at once, one build; cells no longer move each other).
# M1 M2[0] .07->.05, M2 T[1] 20->30, M4 T[3] 11->14, M5 two-person P[4] 3->4, P2-P4 solo E 8->9, P5 solo E[4] 3->5. 60 runs each, verdict.sh. Stop after.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
echo "$(date +%m-%d\ %H:%M) start" >> "$L/queue87.wait"
sleep 30
B=yes
for c in "T3M1 M1S3 80 85" "T3M2 M2S3 65 70" "T5M4 M4S3 35 40" "T3M5 M5S3 20 25" "T3P2 P2S3 65 70" "T4P3 P3S3 50 55" "T2P4 P4S3 35 40" "T3P5 P5S3 20 25"; do set -- $c
  until [ "$(ciopen)" = "0" ]; do sleep 60; done
  for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
  until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2
  echo "$(date +%m-%d\ %H:%M) $1 build=$B editors=$n free=$(freegb)GB" >> "$L/queue87.wait"
  PAR=$n bash "$S/job2.sh" "$1" $B "$1:$2" "${1}b:$2"
  if grep -qE "FAILED|INCOMPLETE|stop" "$S/job-$1.out"; then echo "$1 FAILED $(grep -E 'FAILED|INCOMPLETE|stop' "$S/job-$1.out" | head -1)" >> "$L/queue.log"; echo stop87 >> "$L/queue.log"; exit 1; fi
  B=no
  bash "$L/verdict.sh" "$1" $3 $4 P > "$L/$1.result"; date >> "$L/$1.result"
  echo "$1 $(head -1 "$L/$1.result")" >> "$L/queue.log"
done
echo done87 >> "$L/queue.log"
