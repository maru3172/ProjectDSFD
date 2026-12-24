#!/bin/bash
# 12-18 09:0x (user: finish the partner bot work before 11:30): when S3's result is logged, pause the balance queue,
# build (the sim gained -SingleSimMannequinAI), run the partner re-measurement vs TwoStage (960 runs), then resume S4-S5.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
P="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
until grep -aq "^12-18 [0-9:]* S3 60(5.9)" "$L/queue.log"; do sleep 10; done
for p in $(ps -ef | awk '/queue102\.sh|job2\.sh|ladderPar\.sh/ && !/awk/{print $2}'); do kill $p 2>/dev/null; done
sleep 2; taskkill //F //IM UnrealEditor-Cmd.exe > /dev/null 2>&1; sleep 3
echo "$(date +%m-%d\ %H:%M) queue102 paused after S3 for the partner re-measurement vs TwoStage (to finish before 11:30); S4-S5 resume after (queue103)" >> "$L/queue.log"
while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
cd "$P" && pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 > "$L/partner_first_build.txt" 2>&1
if grep -q "종료 코드 0" "$L/partner_first_build.txt"; then
  echo "$(date +%m-%d\ %H:%M) build ok; partner re-measurement vs TwoStage started (look-back bot, then no-look-back bot)" >> "$L/queue.log"
  bash /c/Users/maru3/.claude/jobs/f496cd75/tmp/p120ts/both.sh
  echo "$(date +%m-%d\ %H:%M) partner re-measurement vs TwoStage done" >> "$L/queue.log"
else
  echo "$(date +%m-%d\ %H:%M) build FAILED; partner re-measurement not started (see partner_first_build.txt)" >> "$L/queue.log"
fi
while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; do sleep 20; done
cd "$L" && exec bash queue103.sh
