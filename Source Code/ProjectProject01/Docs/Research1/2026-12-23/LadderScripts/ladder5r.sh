cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
P=ProjectProject01.Simulation.BotMatch.Ladder
run(){ "$E" "$W" -ExecCmds="Automation RunTests ${2#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/Saved/Logs/Ladder-$1-v5.log")" > /dev/null 2>&1; echo "$1 done"; }
l=""; for r in 06 07 08 09 10; do l="$l+$P.H3S2.Run$r"; done; for c in 3 4 5; do for r in 01 02 03 04 05 06 07 08 09 10; do l="$l+$P.H3S$c.Run$r"; done; done
run H2 "$l"
l=""; for c in 1 2 3 4 5; do for r in 01 02 03 04 05 06 07 08 09 10; do l="$l+$P.P${c}S3.Run$r"; done; done
run P "$l"
