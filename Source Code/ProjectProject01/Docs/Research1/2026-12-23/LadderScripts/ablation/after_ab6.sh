#!/bin/bash
# 12-19 10:3x: after ablation 5 (A* only), build the "existing AI" switch (SafeBuild + unit tests via the first measurement)
# and measure ablation 6 on M3, 120 games. Waits for idle editors/compilers and open build checks like every queue.
A="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ablation"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
until grep -aq "ablation 5 (A\* only) done" "$A/queue.log"; do sleep 60; done
export LADDER_STATE="$A"; cd "$A"
BUILD_FIRST=yes SIMARGS="-BotSimAblate=Player" bash "$T/RunCellQueue.sh" cells-ab6.txt
echo "$(date +%m-%d\ %H:%M) ablation 6 (existing AI) done" >> "$A/queue.log"
