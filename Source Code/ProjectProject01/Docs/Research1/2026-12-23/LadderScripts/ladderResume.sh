# usage: ladderResume.sh <logdir> <config> : runs only the Run01..Run30 not yet recorded in <logdir>/<config>*.log
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
P=ProjectProject01.Simulation.BotMatch.Ladder; D=Saved/Logs/$1; c=$2; mkdir -p $D
done_runs() { cat $D/$c*.log 2>/dev/null | tr -d '\000' | grep -a 'Display: \[BotSim\] Run=Ladder' | grep -av 'Result=Unfinished' | grep -aoE "Run=Ladder\.$c\.Run[0-9]+" | grep -oE '[0-9]+$' | sort -u; }
Done=$(done_runs)
l=""; for r in $(seq -w 1 30); do echo "$Done" | grep -qx "$r" || l="$l+$P.$c.Run$r"; done
if [ -n "$l" ]; then
  log=$D/$c.part$(date +%H%M%S).log
  "$E" "$W" -ExecCmds="Automation RunTests ${l#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -BotSimLimit=2400 -abslog="$(cygpath -w "$PWD/$log")" > /dev/null 2>&1
fi
echo "$1/$c $(done_runs | wc -l)/30"
