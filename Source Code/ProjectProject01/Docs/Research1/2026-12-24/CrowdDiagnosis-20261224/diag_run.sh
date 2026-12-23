#!/bin/bash
# 12-24: crowd-cause diagnosis runs (TwoStage only, look-back bot, research 1 conditions). usage: bash diag_run.sh <runs> <tag>
UE="/c/Program Files/Epic Games/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
P='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01\ProjectDFSD.uproject'
T="/c/Users/maru3/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01/Saved/Research1/CrowdDiagnosis-20261224"
N=$1; TAG=$2
COMMON="-unattended -nopause -nosplash -RenderOffscreen -SingleSimMap=ShutterGeneratorTestLevel -SingleSimExitFrom=LevelTest01 -SingleSimLookBack -SingleSimRuns=$N"
run(){ # name extra
  "$UE" "$P" "-ExecCmds=Automation RunTests ProjectProject01.Simulation.SingleCompare.Chase.TwoStage; Quit" $COMMON $2 "-abslog=$(cygpath -w "$T/$1.log")" > /dev/null 2>&1
  echo "$(date +%H:%M) $1 exit $? runs=$(tr -d '\000' < "$T/$1.log" | grep -a '\[SingleSim\] Run=' | grep -avc LogAutomation) diag=$(tr -d '\000' < "$T/$1.log" | grep -a '\[SingleSim\] CrowdDiag' | grep -avc LogAutomation)" >> "$T/progress.txt"
}
echo "$(date +%m-%d\ %H:%M) start $TAG runs=$N" >> "$T/progress.txt"
if [ "$TAG" = check ]; then run check_short ""; else run ${TAG}_short "" & run ${TAG}_long "-SingleSimWaypoints=4" & wait; fi
echo "$(date +%H:%M) done $TAG" >> "$T/progress.txt"
