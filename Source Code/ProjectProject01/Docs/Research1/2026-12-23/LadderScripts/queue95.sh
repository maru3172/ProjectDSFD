# 12-11: issue #18 folder check (measurement ID A3 = current code c2ac1df built from scratch in a fresh worktree). Compare with the main folder P3 on the same P3 setting: T4P3 46.7% (12-10).
# Build ProjectDSFD-wt-a3 once (+ unit tests), run P3 60 runs (A3P3 + A3P3b, config P3S3 like R1P3), judge with verdict.sh. Stop after.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
WT="/c/DSFD/ProjectDSFD-wt-a3/Source Code/ProjectProject01"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
echo "$(date +%m-%d\ %H:%M) start" >> "$L/queue95.wait"
sleep 30
until [ "$(ciopen)" = "0" ]; do sleep 60; done
for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2
echo "$(date +%m-%d\ %H:%M) A3P3 editors=$n free=$(freegb)GB" >> "$L/queue95.wait"
PROJ="$WT" PAR=$n bash "$S/job2.sh" A3P3 yes "A3P3:P3S3" "A3P3b:P3S3"
LOGS="$WT/Saved/Logs" bash "$L/verdict.sh" A3P3 50 55 P > "$L/A3P3.result"; date >> "$L/A3P3.result"
grep -E "FAIL|fail|stop|INCOMPLETE" "$S/job-A3P3.out" >> "$L/A3P3.result"
echo "A3P3 $(head -1 "$L/A3P3.result")" >> "$L/queue.log"; echo done95 >> "$L/queue.log"
