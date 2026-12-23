#!/bin/bash
# 12-19 11:1x (replaces after_ab6.sh): after ablation 5 (A* only) -> build (SafeBuild + unit tests via the first measurement)
# -> ablation 6 existing AI: M3 (-BotSimAblate=Player) and S3 (-BotSimAblate=Walker), 120 games each -> behaviour runs: conditions
# 0 (all on) .. 5 (all four off) x M3/S3 x 30 games (BH<k><cell>), for the per-algorithm behaviour counters.
A="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ablation"
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder"
until grep -aq "ablation 5 (A\* only) done" "$A/queue.log"; do sleep 60; done
export LADDER_STATE="$A"; cd "$A"
BUILD_FIRST=yes SIMARGS="-BotSimAblate=Player" bash "$T/RunCellQueue.sh" cells-ab6.txt || exit 1
grep -aq "RunCellQueue stopped" <(tail -3 "$A/queue.log") && exit 1
BUILD_FIRST=no SIMARGS="-BotSimAblate=Walker" bash "$T/RunCellQueue.sh" cells-ab6s.txt
echo "$(date +%m-%d\ %H:%M) ablation 6 (existing AI, M3 + S3) done" >> "$A/queue.log"
args=("" "-BotSimAblate=Shared" "-BotSimAblate=Adapt" "-BotSimAblate=Utility" "-BotSimAblate=Steer" "-BotSimAblate=Shared,Adapt,Utility,Steer")
for k in 0 1 2 3 4 5; do for c in M3 S3; do
  conf=M3S3; [ $c = S3 ] && conf=H3S3
  while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done
  SIMARGS="${args[$k]}" PAR=2 bash "$T/MeasureCell.sh" BH$k$c no BH$k$c:$conf
  echo "$(date +%m-%d\ %H:%M) behaviour BH$k$c $(tail -1 "$A/job-BH$k$c.out")" >> "$A/queue.log"
done; done
echo "$(date +%m-%d\ %H:%M) behaviour runs done" >> "$A/queue.log"
