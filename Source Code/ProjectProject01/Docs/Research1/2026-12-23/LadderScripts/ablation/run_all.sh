#!/bin/bash
# 12-18 ablation test + tick-split check (log: Docs/WorkLogs/2026-12-18_봇전_알고리즘_빼기실험.md). Uses Tools/BalanceLadder on the
# main working copy, already built and unit-tested (BUILD_FIRST=no). State and queue.log stay in this folder, apart from balance.
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
export LADDER_STATE="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ablation"
cd "$LADDER_STATE"
BUILD_FIRST=no SIMARGS="" bash "$T/RunCellQueue.sh" cells-tick.txt
names=(x Shared Adapt Utility Steer)
for k in 1 2 3 4; do BUILD_FIRST=no SIMARGS="-BotSimAblate=${names[$k]}" bash "$T/RunCellQueue.sh" cells-ab$k.txt; done
echo "$(date +%m-%d\ %H:%M) ablation run_all done" >> "$LADDER_STATE/queue.log"
