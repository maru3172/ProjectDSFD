# 12-10 21:1x: S2 recheck R4S2 = 68.3% (band 75-80, beyond E). Same S2 setting earlier: T13S2 80.0, R3S2 78.3. User chose
# "한 번 더 재기": one more 60 runs on the same B20 build after queue91 (R5S2, next S2 recheck number), then judge on
# R4S2 + R5S2 (120 games) - tune S2 only if that is out of band.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
until grep -qE "^done91" "$L/queue.log"; do sleep 30; done
until [ "$(ciopen)" = "0" ]; do sleep 60; done
for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2
echo "$(date +%m-%d\ %H:%M) R5S2 editors=$n free=$(freegb)GB" >> "$L/queue91.wait"
PAR=$n bash "$S/job2.sh" R5S2 no "R5S2:H3S2" "R5S2b:H3S2"
bash "$L/verdict.sh" R5S2 75 80 S > "$L/R5S2.result"; date >> "$L/R5S2.result"
echo "R5S2 $(head -1 "$L/R5S2.result")" >> "$L/queue.log"
echo done92 >> "$L/queue.log"
