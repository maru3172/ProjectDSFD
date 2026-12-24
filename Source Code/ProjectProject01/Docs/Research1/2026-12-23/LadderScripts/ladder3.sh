cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
run_ladder(){ local name=$1; shift; local list=""; for c in "$@"; do for r in 01 02 03 04 05 06 07 08 09 10; do list="$list+ProjectProject01.Simulation.BotMatch.Ladder.$c.Run$r"; done; done
  "$E" "$W" -ExecCmds="Automation RunTests ${list#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/Saved/Logs/Ladder-$name-v3.log")" > /dev/null 2>&1; echo "$name ladder done"; }
run_ladder M M1S3 M2S3 M3S3 M4S3 M5S3
run_ladder H H3S1 H3S2 H3S3 H3S4 H3S5
for f in M H; do echo "== $f"; tr -d '\000' < Saved/Logs/Ladder-$f-v3.log > "/tmp/ladder-$f.txt"
  grep -a "Display: \[BotSim\] Run=Ladder" "/tmp/ladder-$f.txt" | sed -E 's/.*Run=Ladder\.([A-Z0-9]+)\.(Run[0-9]+).*Result=([A-Za-z]+).*/\1 \2 \3/' | sort -u | awk '{c[$1" "$3]++} END{for(k in c) print k, c[k]}' | sort
  echo "BotShutter: $(grep -a 'Display: \[BotShutter\]' "/tmp/ladder-$f.txt" | grep -ac 'exit row') exit-row opens, $(grep -a 'Display: \[BotShutter\]' "/tmp/ladder-$f.txt" | grep -ac corridor) corridor opens"
  echo "escaped events: $(grep -ac 'escaped at' "/tmp/ladder-$f.txt")"; done
