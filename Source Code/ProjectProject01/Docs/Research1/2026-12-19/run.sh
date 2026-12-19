#!/bin/bash
# 12-19 research 1 (chase dispersion): A* (Chase.Basic) vs TwoStage, shutter map, 120 runs per condition, two editors at a time.
# usage: bash run.sh <bot: look|rear>   look = look-back bot (-SingleSimLookBack), rear = bot that never looks back.
UE="/c/Program Files/Epic Games/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
P='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\ProjectDFSD.uproject'
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/research1"; B=$1
LB=""; [ "$B" = look ] && LB="-SingleSimLookBack"
COMMON="-unattended -nopause -nosplash -RenderOffscreen -SingleSimMap=ShutterGeneratorTestLevel -SingleSimExitFrom=LevelTest01 $LB -SingleSimRuns=120"
run(){ # name variant extra
  "$UE" "$P" "-ExecCmds=Automation RunTests ProjectProject01.Simulation.SingleCompare.Chase.$2; Quit" $COMMON $3 "-abslog=$(cygpath -w "$T/$1.log")" > /dev/null 2>&1
  echo "$(date +%H:%M) $1 exit $? runs=$(tr -d '\000' < "$T/$1.log" | grep -a '\[SingleSim\] Run=' | grep -avc LogAutomation)" >> "$T/progress.txt"
}
echo "$(date +%m-%d\ %H:%M) start $B" >> "$T/progress.txt"
run ${B}_short_astar Basic "" & run ${B}_short_twostage TwoStage "" & wait
run ${B}_long_astar Basic "-SingleSimWaypoints=4" & run ${B}_long_twostage TwoStage "-SingleSimWaypoints=4" & wait
echo "$(date +%H:%M) done $B" >> "$T/progress.txt"
