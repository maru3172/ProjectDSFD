#!/bin/bash
# 12-19 19:5x (user: legacy conditions, 60 games per condition, core 3-tier first): ablation test under the ladder conditions
# the 720 all-on games were measured in (-BotSimLegacy), on the build whose ablation switches reach the bots.
# OB<k><cell> = 60 games (OB + OBb). k: 0 all on (behaviour/cost baseline), 5 all four off (A* only), 6 existing
# (M3 engine BT, S3 walker 30 games), then 1 shared, 2 adapt, 3 utility, 4 steer.
A="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ablation"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
export LADDER_STATE="$A"; cd "$A"
idle(){ while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done; }
cell(){ # k cell extra-ablate
  local conf=M3S3; [ $2 = S3 ] && conf=H3S3
  idle; SIMARGS="-BotSimLegacy $3" PAR=2 bash "$T/MeasureCell.sh" OB$1$2 no OB$1$2:$conf OB$1$2b:$conf
  local side=M; [ $2 = S3 ] && side=S; local tgt=50; [ $2 = S3 ] && tgt=60
  echo "$(date +%m-%d\ %H:%M) legacy OB$1$2 $(bash "$T/JudgeCell.sh" OB$1$2 $tgt $tgt $side | cut -c1-70)" >> "$A/queue.log"; }
echo "$(date +%m-%d\ %H:%M) start olegacy (legacy conditions, 60 games per condition)" >> "$A/queue.log"
cell 0 M3 ""; cell 0 S3 ""
cell 5 M3 "-BotSimAblate=Shared,Adapt,Utility,Steer"; cell 5 S3 "-BotSimAblate=Shared,Adapt,Utility,Steer"
cell 6 M3 "-BotSimAblate=Player"
idle; SIMARGS="-BotSimLegacy -BotSimAblate=Walker" PAR=2 bash "$T/MeasureCell.sh" OB6S3 no OB6S3:H3S3
echo "$(date +%m-%d\ %H:%M) legacy OB6S3 (walker, 30) $(bash "$T/JudgeCell.sh" OB6S3 60 60 S | cut -c1-70)" >> "$A/queue.log"
echo "$(date +%m-%d\ %H:%M) olegacy core 3-tier done" >> "$A/queue.log"
names=(x Shared Adapt Utility Steer)
for k in 1 2 3 4; do cell $k M3 "-BotSimAblate=${names[$k]}"; cell $k S3 "-BotSimAblate=${names[$k]}"; done
echo "$(date +%m-%d\ %H:%M) olegacy done" >> "$A/queue.log"
