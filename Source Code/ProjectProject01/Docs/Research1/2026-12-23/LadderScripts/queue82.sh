# 12-08 21:3x: measurement paused for the PR #7 CI build (user request). Wait for every unreal-build run, then resume from M3 (M3 was refused at 20:42 because an editor/UBT was running; M4 partial was discarded).
# finish, then measure the remaining check cells: M2-M5, P1-P5, then S2-S4 (60 runs each, no value change). Results only. Stop after.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
sleep 120
until [ "$(ciopen)" = "0" ]; do sleep 60; done
echo "$(date +%m-%d\ %H:%M) CI runs done: $(cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 1 --json conclusion,headSha --jq '.[0] | "\(.conclusion) \(.headSha[0:7])"' 2>/dev/null)" >> "$L/queue82.wait"
for c in "R2 M3 M3S3" "R2 M4 M4S3" "R1 M5 M5S3" "R1 P1 P1S3" "R1 P2 P2S3" "R1 P3 P3S3" "R2 P4 P4S3" "R1 P5 P5S3" "R3 S2 H3S2" "R3 S3 H3S3" "R1 S4 H3S4"; do set -- $c
  for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
  until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2; echo "$(date +%m-%d\ %H:%M) $1$2 editors=$n free=$(freegb)GB" >> "$L/queue82.wait"
  PAR=$n bash "$L/one.sh" $1 $2 $3; sleep 2; echo "$1$2 $(head -1 "$L/$1$2.result")" >> "$L/queue.log"
done
echo done82 >> "$L/queue.log"
