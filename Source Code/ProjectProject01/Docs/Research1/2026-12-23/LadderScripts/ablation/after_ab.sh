#!/bin/bash
# 12-19 08:1x: after run_all.sh (ablations 1-4), run ablation 5 = all four switches off ("A* only", user request), 120 games per cell.
A="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ablation"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
until grep -aq "ablation run_all done" "$A/queue.log"; do sleep 60; done
export LADDER_STATE="$A"; cd "$A"
BUILD_FIRST=no SIMARGS="-BotSimAblate=Shared,Adapt,Utility,Steer" bash "$T/RunCellQueue.sh" cells-ab5.txt
echo "$(date +%m-%d\ %H:%M) ablation 5 (A* only) done" >> "$A/queue.log"
