# 12-10: S-cell recheck after the M/P second round (user: "쟤네 셋 재면 마지막으로 S칸 한번 더 재보자"). No value change, same B20 build
# (cell split + bot-match one-life rescue rule). 60 runs each, verdict.sh with S (mannequin wins). Stop after.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
until grep -qE "^done90|T3P4 skipped" "$L/queue.log"; do sleep 30; done
for c in "R4S1 H3S1 90 95" "R4S2 H3S2 75 80" "R4S3 H3S3 60 65" "R2S4 H3S4 45 50" "R4S5 H3S5 30 35"; do set -- $c
  until [ "$(ciopen)" = "0" ]; do sleep 60; done
  for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
  until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2
  echo "$(date +%m-%d\ %H:%M) $1 editors=$n free=$(freegb)GB" >> "$L/queue91.wait"
  PAR=$n bash "$S/job2.sh" "$1" no "$1:$2" "${1}b:$2"
  bash "$L/verdict.sh" "$1" $3 $4 S > "$L/$1.result"; date >> "$L/$1.result"
  echo "$1 $(head -1 "$L/$1.result")" >> "$L/queue.log"
done
echo done91 >> "$L/queue.log"
