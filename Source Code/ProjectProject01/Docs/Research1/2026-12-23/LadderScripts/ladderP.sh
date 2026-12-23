OUT="C:/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/tasks/bt6qzbksv.output"
until grep -q "H ladder done" "$OUT" && ! tasklist | grep -qi "UnrealEditor"; do sleep 30; done
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
list=""; for c in P1S3 P2S3 P3S3 P4S3 P5S3; do for r in 01 02 03 04 05 06 07 08 09 10; do list="$list+ProjectProject01.Simulation.BotMatch.Ladder.$c.Run$r"; done; done
"$E" "$W" -ExecCmds="Automation RunTests ${list#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/Saved/Logs/Ladder-P-v3.log")" > /dev/null 2>&1
echo "P ladder done"
