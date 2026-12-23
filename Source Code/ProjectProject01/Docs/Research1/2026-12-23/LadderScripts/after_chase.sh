#!/bin/bash
# 12-18: unattended chain. 1) wait for the chase comparison (look-back bot), 2) run the chase check with the no-look-back bot,
# 3) start the balance queue (queue102, P2-S5). Two editors at most at any time.
J=/c/Users/maru3/.claude/jobs/f496cd75/tmp
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; do sleep 30; done; }
until grep -q "done" $J/chase/progress.txt 2>/dev/null; do sleep 30; done
idle; echo "$(date +%m-%d\ %H:%M) chase (look-back bot) done, starting chase check with the no-look-back bot" >> "$L/queue.log"
(cd $J/chase_nl && bash run.sh)
idle; echo "$(date +%m-%d\ %H:%M) chase check (no-look-back bot) done, starting queue102" >> "$L/queue.log"
cd "$L" && exec bash queue102.sh
