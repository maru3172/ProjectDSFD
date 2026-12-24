# 12-10 22:5x: S4 recheck R2S4 = 56.7% (band 45-50, beyond E by 0.1). Same S4 setting earlier: T10S4 45.0, R1S4 51.7. Same rule
# as the S2 choice ("한 번 더 재기"): one more 60 runs on the same B20 build after queue92 (R3S4), then judge on
# R2S4 + R3S4 (120 games) - tune S4 only if that is out of band.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"; G="/c/Program Files/GitHub CLI/gh.exe"
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
freegb(){ powershell -NoProfile -NonInteractive -Command "[int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory/1MB)" </dev/null | tr -d '\r'; }
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
until grep -qE "^done92" "$L/queue.log"; do sleep 30; done
until [ "$(ciopen)" = "0" ]; do sleep 60; done
for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost"; do sleep 20; done; sleep 20; done
until [ "$(freegb)" -ge 6 ]; do sleep 120; done; n=1; [ "$(freegb)" -ge 12 ] && n=2
echo "$(date +%m-%d\ %H:%M) R3S4 editors=$n free=$(freegb)GB" >> "$L/queue91.wait"
PAR=$n bash "$S/job2.sh" R3S4 no "R3S4:H3S4" "R3S4b:H3S4"
bash "$L/verdict.sh" R3S4 45 50 S > "$L/R3S4.result"; date >> "$L/R3S4.result"
echo "R3S4 $(head -1 "$L/R3S4.result")" >> "$L/queue.log"
echo done93 >> "$L/queue.log"
