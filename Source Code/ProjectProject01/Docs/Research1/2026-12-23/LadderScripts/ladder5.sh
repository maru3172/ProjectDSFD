cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
P=ProjectProject01.Simulation.BotMatch.Ladder
run(){ local name=$1; shift; local l="$1"; "$E" "$W" -ExecCmds="Automation RunTests ${l#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/Saved/Logs/Ladder-$name-v5.log")" > /dev/null 2>&1; echo "$name done"; }
run Unit "ProjectProject01.Bots.AdaptivePolicy"
grep -a "Test Completed" Saved/Logs/Ladder-Unit-v5.log | tr -d '\000' | sed -E 's/.*Result=\{([A-Za-z]+)\}.*/unit \1/'
for g in M H P; do l=""; for c in 1 2 3 4 5; do case $g in M) n=M${c}S3;; H) n=H3S$c;; P) n=P${c}S3;; esac; for r in 01 02 03 04 05 06 07 08 09 10; do l="$l+$P.$n.Run$r"; done; done; run $g "$l"; done
