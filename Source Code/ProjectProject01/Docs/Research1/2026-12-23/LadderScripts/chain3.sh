set -u
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 > /dev/null 2>&1; echo "build exit $?"
tr -d '\000' < Saved/Logs/SafeBuild.log | tail -60 | grep -aE "error C|error :|Result:"
tr -d '\000' < Saved/Logs/SafeBuild.log | tail -60 | grep -aq "Result: Succeeded" || { echo "build failed"; exit 1; }
"$E" "$W" -run=pythonscript -script="$(cygpath -w "$PWD/Tools/PlaceFireShutterLayout.py")" -unattended -nopause -nosplash -abslog="$(cygpath -w "$PWD/Saved/Logs/Place3.log")" > /dev/null 2>&1; echo "place exit $?"
tr -d '\000' < Saved/Logs/Place3.log | grep -aE '"exit_rows"|"compartment_lines"|warnings|no passage|Traceback|Error:' | grep -av "LoadErrors" | head -20
"$E" "$W" -run=pythonscript -script="$(cygpath -w "$PWD/Tools/RebuildMatchNavigation.py")" -unattended -nopause -nosplash -abslog="$(cygpath -w "$PWD/Saved/Logs/Nav3.log")" > /dev/null 2>&1; echo "nav exit $?"
tr -d '\000' < Saved/Logs/Nav3.log | grep -a "\[NavRebuild\]" | sed 's/.*\[NavRebuild\]/[NavRebuild]/'
T="ProjectProject01.Editor+ProjectProject01.ShutterLayout+ProjectProject01.Lighting+ProjectProject01.CustomRules+ProjectProject01.Multiplayer+ProjectProject01.Elevator+ProjectProject01.CaseRecords.ShutterAuthorityAndLegacy+ProjectProject01.Review+ProjectProject01.Bots"
rm -f Saved/Logs/MapLook.log
"$E" "$W" -ExecCmds="Automation RunTests $T; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/Saved/Logs/MapLook.log")" > /dev/null 2>&1
OK=$(tr -d '\000' < Saved/Logs/MapLook.log | grep -ac "Test Completed. Result={Success}"); BAD=$(tr -d '\000' < Saved/Logs/MapLook.log | grep -a "Test Completed. Result=" | grep -avc "Result={Success}")
echo "tests success $OK fail $BAD"
tr -d '\000' < Saved/Logs/MapLook.log | grep -a "Test Completed. Result=" | grep -av "Result={Success}" | cut -c1-220
tr -d '\000' < Saved/Logs/MapLook.log | grep -aE "escape volume|Error: .*Expected" | grep -av "\[log\]" | cut -c1-240 | head -10
[ "$BAD" = "0" ] && [ "$OK" -gt 0 ] || { echo "tests failed, ladder skipped"; exit 1; }
run_ladder(){ local name=$1; shift; local list=""; for c in "$@"; do for r in 01 02 03 04 05 06 07 08 09 10; do list="$list+ProjectProject01.Simulation.BotMatch.Ladder.$c.Run$r"; done; done
  "$E" "$W" -ExecCmds="Automation RunTests ${list#+}; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/Saved/Logs/Ladder-$name-v3.log")" > /dev/null 2>&1; echo "$name ladder done"; }
run_ladder M M1S3 M2S3 M3S3 M4S3 M5S3
run_ladder H H3S1 H3S2 H3S3 H3S4 H3S5
for f in M H; do echo "== $f"; tr -d '\000' < Saved/Logs/Ladder-$f-v3.log | grep -a "\[BotSim\] Run=Ladder" | grep -av "\[log\]" | sed -E 's/.*Run=Ladder\.([A-Z0-9]+)\.(Run[0-9]+).*Result=([A-Za-z]+).*/\1 \2 \3/' | sort -u | awk '{c[$1" "$3]++} END{for(k in c) print k, c[k]}' | sort
  echo "BotShutter: $(tr -d '\000' < Saved/Logs/Ladder-$f-v3.log | grep -a 'Display: \[BotShutter\]' | grep -ac 'exit row') exit-row opens, $(tr -d '\000' < Saved/Logs/Ladder-$f-v3.log | grep -a 'Display: \[BotShutter\]' | grep -ac corridor) corridor opens"; done
