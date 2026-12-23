# 12-10: M4 2nd try T6M4 (T[3] back to 11, two-person P[3] 8->9). Runs after queue87 and the B20 build (rescue rule + M4 values). 60 runs, verdict. Stop after.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
until grep -qE "^done87|^stop87" "$L/queue.log"; do sleep 30; done
until [ -f "$S/job-B20.done" ] && [ "$(stat -c %Y "$S/job-B20.done")" -gt "$(stat -c %Y "$L/queue87.wait")" ]; do sleep 30; done
grep -q ok "$S/job-B20.done" || { echo "T6M4 skipped: B20 build failed" >> "$L/queue.log"; exit 1; }
for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
echo "$(date +%m-%d\ %H:%M) T6M4 start" >> "$L/queue88.wait"
PAR=2 bash "$S/job2.sh" T6M4 no "T6M4:M4S3" "T6M4b:M4S3"
bash "$L/verdict.sh" T6M4 35 40 P > "$L/T6M4.result"; date >> "$L/T6M4.result"
echo "T6M4 $(head -1 "$L/T6M4.result")" >> "$L/queue.log"; echo done88 >> "$L/queue.log"
