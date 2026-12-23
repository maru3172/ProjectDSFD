#!/bin/bash
# After the rear queue: rerun look_long_basic runs 87-99 (the editor hung after run 86 at 21:57 on 12-23).
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Research1/EngineBaseline-20261223"
UE="/c/Program Files/Epic Games/UE_5.9/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
P='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01\ProjectDFSD.uproject'
until grep -q "done rear" "$T/progress.txt"; do sleep 30; done
names=$(for r in $(cat "$T/look_long_basic.missing.txt"); do printf "ProjectProject01.Simulation.SingleCompare.Chase.Basic.Run%02d+" $r; done); names=${names%+}
echo "$(date +%H:%M) refill look_long_basic runs $(cat "$T/look_long_basic.missing.txt")" >> "$T/progress.txt"
"$UE" "$P" "-ExecCmds=Automation RunTests $names; Quit" -unattended -nopause -nosplash -RenderOffscreen -SingleSimMap=ShutterGeneratorTestLevel -SingleSimExitFrom=LevelTest01 -SingleSimLookBack -SingleSimRuns=120 -SingleSimWaypoints=4 "-abslog=$(cygpath -w "$T/look_long_basic_b.log")" > /dev/null 2>&1
echo "$(date +%H:%M) look_long_basic_b exit $? runs=$(tr -d '\000' < "$T/look_long_basic_b.log" | grep -a '\[SingleSim\] Run=' | grep -avc LogAutomation)" >> "$T/progress.txt"
echo "$(date +%H:%M) refill done" >> "$T/progress.txt"
