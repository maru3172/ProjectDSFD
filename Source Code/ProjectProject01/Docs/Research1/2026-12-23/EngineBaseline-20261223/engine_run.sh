#!/bin/bash
# 12-23: three-AI chase check (engine baseline vs TwoStage vs the project's older AI, research 1 conditions), 120 games each.
# usage: bash engine_run.sh <bot: look|rear>
UE="/c/Program Files/Epic Games/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
P='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01\ProjectDFSD.uproject'
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Research1/EngineBaseline-20261223"; B=$1
LB=""; [ "$B" = look ] && LB="-SingleSimLookBack"
COMMON="-unattended -nopause -nosplash -RenderOffscreen -SingleSimMap=ShutterGeneratorTestLevel -SingleSimExitFrom=LevelTest01 $LB -SingleSimRuns=120"
run(){ # name variant extra
  "$UE" "$P" "-ExecCmds=Automation RunTests ProjectProject01.Simulation.SingleCompare.Chase.$2; Quit" $COMMON $3 "-abslog=$(cygpath -w "$T/$1.log")" > /dev/null 2>&1
  echo "$(date +%H:%M) $1 exit $? runs=$(tr -d '\000' < "$T/$1.log" | grep -a '\[SingleSim\] Run=' | grep -avc LogAutomation)" >> "$T/progress.txt"
}
echo "$(date +%m-%d\ %H:%M) start $B" >> "$T/progress.txt"
run ${B}_short_engine Engine "" & run ${B}_short_twostage TwoStage "" & run ${B}_short_basic Basic "" & wait
run ${B}_long_engine Engine "-SingleSimWaypoints=4" & run ${B}_long_twostage TwoStage "-SingleSimWaypoints=4" & run ${B}_long_basic Basic "-SingleSimWaypoints=4" & wait
echo "$(date +%H:%M) done $B" >> "$T/progress.txt"
