cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
P=ProjectProject01.Simulation.BotMatch.Ladder; mkdir -p Saved/Logs/L30b
for c in M1S3 M2S3 M3S3 M4S3 M5S3 P1S3 P2S3 P3S3 P4S3 P5S3 H3S1 H3S2 H3S3 H3S4 H3S5; do
  log=Saved/Logs/L30b/$c.log
  if [ -f "$log" ] && [ "$(tr -d '\000' < "$log" | grep -a 'Display: \[BotSim\] Run=Ladder' | sed -E 's/.*(Run[0-9]+) .*/\1/' | sort -u | wc -l)" -ge 30 ]; then echo "$c already done"; continue; fi
  l=""; for r in $(seq -w 1 30); do l="$l+$P.$c.Run$r"; done
  "$E" "$W" -ExecCmds="Automation RunTests ${l#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/$log")" > /dev/null 2>&1
  echo "$c done $(tr -d '\000' < "$log" | grep -ac 'Display: \[BotSim\] Run=Ladder')"
done
