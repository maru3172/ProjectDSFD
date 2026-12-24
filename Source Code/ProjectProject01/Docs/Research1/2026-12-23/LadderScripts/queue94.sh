# 12-11 08:1x: S2 and S4 tuning on Develop/BotBalance4 (user: "바로 S2·S4 조정"). S2 = level-2 ShutterOpenDelay 2x -> 3x,
# S4 = survivor-team level-4 start exit knowledge .3 -> .85. Build + unit tests with the first job, then 60 runs each.
# IDs: T14S2 (after T13S2), T11S4 (after T10S4).
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
for c in "T14S2 H3S2 75 80 yes" "T11S4 H3S4 45 50 no"; do set -- $c
  until [ "$(ciopen)" = "0" ]; do sleep 60; done
  for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
  until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2
  echo "$(date +%m-%d\ %H:%M) $1 editors=$n free=$(freegb)GB build=$5" >> "$L/queue91.wait"
  PAR=$n bash "$S/job2.sh" "$1" "$5" "$1:$2" "${1}b:$2"
  if [ "$(cat "$S/job-$1.done" 2>/dev/null)" != ok ]; then echo "$1 build or unit test failed - stop ($(tail -2 "$S/job-$1.out" | tr '\n' ' '))" >> "$L/queue.log"; echo done94 >> "$L/queue.log"; exit 1; fi
  bash "$L/verdict.sh" "$1" $3 $4 S > "$L/$1.result"; date >> "$L/$1.result"
  echo "$1 $(head -1 "$L/$1.result")" >> "$L/queue.log"
done
echo done94 >> "$L/queue.log"
