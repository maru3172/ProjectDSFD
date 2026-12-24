# 12-10: issue #18 check A2 = current code (Develop/BotBalance3) with only the 12-04 stranded fix undone (uncommitted, A2_stranded-undo.patch).
# Build the main folder once (+ unit tests), run P3 60 runs (A2P3 + A2P3b, config P3S3 like R1P3), judge with verdict.sh. Stop after.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
echo "$(date +%m-%d\ %H:%M) start" >> "$L/queue86.wait"
sleep 30
until [ "$(ciopen)" = "0" ]; do sleep 60; done
for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2
echo "$(date +%m-%d\ %H:%M) A2P3 editors=$n free=$(freegb)GB" >> "$L/queue86.wait"
PAR=$n bash "$S/job2.sh" A2P3 yes "A2P3:P3S3" "A2P3b:P3S3"
bash "$L/verdict.sh" A2P3 50 55 P > "$L/A2P3.result"; date >> "$L/A2P3.result"
grep -E "FAIL|fail|stop|INCOMPLETE" "$S/job-A2P3.out" >> "$L/A2P3.result"
echo "A2P3 $(head -1 "$L/A2P3.result")" >> "$L/queue.log"; echo done86 >> "$L/queue.log"
