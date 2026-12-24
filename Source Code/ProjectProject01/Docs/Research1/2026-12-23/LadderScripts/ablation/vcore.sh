#!/bin/bash
# 12-19 19:xx: core 3-tier ablation on the build whose test switches reach the bots (V = verified). 0 all on, 5 A* only,
# 6 existing (M3 engine BT 120 games; S3 walker 30 games, out of time = failed escape). Already built and unit-tested.
A="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ablation"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
export LADDER_STATE="$A"; cd "$A"
echo "$(date +%m-%d\ %H:%M) start vcore (verified switches)" >> "$A/queue.log"
BUILD_FIRST=no SIMARGS="" bash "$T/RunCellQueue.sh" cells-v0.txt
BUILD_FIRST=no SIMARGS="-BotSimAblate=Shared,Adapt,Utility,Steer" bash "$T/RunCellQueue.sh" cells-v5.txt
BUILD_FIRST=no SIMARGS="-BotSimAblate=Player" bash "$T/RunCellQueue.sh" cells-v6m.txt
while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
SIMARGS="-BotSimAblate=Walker" PAR=2 bash "$T/MeasureCell.sh" VB6S3 no VB6S3:H3S3
echo "$(date +%m-%d\ %H:%M) walker VB6S3 $(tail -1 "$A/job-VB6S3.out") | $(bash "$T/JudgeCell.sh" VB6S3 60 60 S | cut -c1-60)" >> "$A/queue.log"
echo "$(date +%m-%d\ %H:%M) vcore done" >> "$A/queue.log"
