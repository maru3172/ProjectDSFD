#!/bin/bash
# 12-18: after the balance 15-cell measurement (queue102) ends: build (the sim gained -SingleSimMannequinAI), then the partner
# re-measurement against TwoStage mannequins (both bots). Stops without measuring if the build fails.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
P="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
until grep -aq "done queue102" "$L/queue.log"; do sleep 60; done
while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 30; done
echo "$(date +%m-%d\ %H:%M) balance done; building for the partner re-measurement (TwoStage)" >> "$L/queue.log"
cd "$P" && pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 > "$L/after_balance_build.txt" 2>&1
if grep -q "종료 코드 0" "$L/after_balance_build.txt"; then
  echo "$(date +%m-%d\ %H:%M) build ok; partner re-measurement vs TwoStage started (look-back bot, then no-look-back bot)" >> "$L/queue.log"
  bash /c/Users/maru3/.claude/jobs/f496cd75/tmp/p120ts/both.sh
  echo "$(date +%m-%d\ %H:%M) partner re-measurement vs TwoStage done" >> "$L/queue.log"
else
  echo "$(date +%m-%d\ %H:%M) build FAILED; partner re-measurement not started (see after_balance_build.txt)" >> "$L/queue.log"
fi
