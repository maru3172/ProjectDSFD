# 12-08 19:3x: previous session end killed the runner and the R1M2 measurement. Re-run the CI build first (every queued/running unreal-build CI run
# finish, then measure the remaining check cells: M2-M5, P1-P5, then S2-S4 (60 runs each, no value change). Results only. Stop after.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
sleep 120
until [ "$(ciopen)" = "0" ]; do sleep 60; done
echo "$(date +%m-%d\ %H:%M) CI runs done: $(cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 1 --json conclusion,headSha --jq '.[0] | "\(.conclusion) \(.headSha[0:7])"' 2>/dev/null)" >> "$L/queue81.wait"
for c in "R1 M2 M2S3" "R1 M3 M3S3" "R1 M4 M4S3" "R1 M5 M5S3" "R1 P1 P1S3" "R1 P2 P2S3" "R1 P3 P3S3" "R2 P4 P4S3" "R1 P5 P5S3" "R3 S2 H3S2" "R3 S3 H3S3" "R1 S4 H3S4"; do set -- $c
  for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
  until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2; echo "$(date +%m-%d\ %H:%M) $1$2 editors=$n free=$(freegb)GB" >> "$L/queue81.wait"
  PAR=$n bash "$L/one.sh" $1 $2 $3; sleep 2; echo "$1$2 $(head -1 "$L/$1$2.result")" >> "$L/queue.log"
done
echo done81 >> "$L/queue.log"
