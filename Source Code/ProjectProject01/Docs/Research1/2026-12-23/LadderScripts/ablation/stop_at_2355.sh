#!/bin/bash
# 12-19 (user: the PC goes off at midnight): stop the ablation chain and its editors at 23:55 so no half-written state is left.
# Finished runs stay; RunLadderParallel resumes the missing runs when the chain is started again.
A="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ablation"
until [ "$(date +%H%M)" -ge 2355 ]; do sleep 30; done
for p in $(ps -ef | awk 'NR>1{print $2}'); do c=$(tr '\0' ' ' < /proc/$p/cmdline 2>/dev/null)
  case "$c" in "/usr/bin/bash olegacy.sh"*|"/usr/bin/bash fifteen_fixed.sh"*|*"run.sh look"*|*"run.sh rear"*|*chain.sh*|"bash /c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Tools/BalanceLadder/"*|"/usr/bin/bash build_watch.sh"*) kill $p;; esac; done
sleep 2; taskkill //F //IM UnrealEditor-Cmd.exe > /dev/null 2>&1
echo "$(date +%m-%d\ %H:%M) stopped for the night (user: PC off at midnight); resume with olegacy.sh (finished runs are skipped)" >> "$A/queue.log"
