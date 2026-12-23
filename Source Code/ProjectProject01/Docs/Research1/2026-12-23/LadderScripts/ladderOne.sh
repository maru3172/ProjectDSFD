# usage: ladderOne.sh <logdir> <config> [config...]
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
P=ProjectProject01.Simulation.BotMatch.Ladder; D=Saved/Logs/$1; shift; mkdir -p $D
for c in "$@"; do
  log=$D/$c.log
  l=""; for r in $(seq -w 1 30); do l="$l+$P.$c.Run$r"; done
  "$E" "$W" -ExecCmds="Automation RunTests ${l#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -BotSimLimit=2400 -abslog="$(cygpath -w "$PWD/$log")" > /dev/null 2>&1
  echo "$c $(tr -d '\000' < "$log" | grep -a 'Display: \[BotSim\] Run=Ladder' | sed -E 's/.*Run=[^ ]*(Run[0-9]+) .*Result=([A-Za-z]+).*/\1 \2/' | sort -u | awk '{print $2}' | sort | uniq -c | tr '\n' ' ')"
done
