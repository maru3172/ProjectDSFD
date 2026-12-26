#!/bin/bash
# 12-25 dilation check (user: "배속만 그렇게 하자"): after F8 S3 ends, build F5 in the worktree,
# then S3 at 4x (K4S3 60, plus F4S3 60 copied) and at 1x (K1S3 120). One editor.
W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
M="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"; Q="$M/Saved/LadderScripts/queue.log"
log(){ echo "$(date +%m-%d\ %H:%M) $*" >> "$Q"; }
until [ -f "$W/Saved/LadderScripts/job-G8S3.done" ]; do sleep 60; done
log "k_queue: F8 S3 job ended ($(cat "$W/Saved/LadderScripts/job-G8S3.done"))"
for d in K4S3 K4S3b K1S3 K1S3b K1S3c K1S3cb; do [ -e "$W/Saved/Logs/$d" ] && { log "k_queue STOP: $d exists"; exit 1; }; done
n=$(pwsh -NoProfile -Command "@(Get-CimInstance Win32_Process -Filter \"Name='UnrealEditor-Cmd.exe'\" | Where-Object { \$_.CommandLine -like '*ChaseDispersion*' }).Count")
[ "$n" = 0 ] || { log "k_queue STOP: $n worktree editors still running"; exit 1; }
cd "$W" || exit 1
git checkout -q Fix/BotBalanceF5 || { log "k_queue STOP: checkout failed"; exit 1; }
[ -z "$(git diff --stat 23e36dc4 HEAD -- Source)" ] || { log "k_queue STOP: F5 source differs"; exit 1; }
log "k_queue: F5 checked out ($(git log --oneline -1 | cut -c1-60)), building"
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 > "$CLAUDE_JOB_DIR/tmp/k_build.log" 2>&1 || { log "k_queue STOP: F5 build failed"; exit 1; }
log "k_queue: F5 built"
for d in F4S3 F4S3b; do [ -e "$W/Saved/Logs/$d" ] || cp -r "$M/Saved/Logs/$d" "$W/Saved/Logs/$d"; done
PROJ="$W" PAR=1 bash "$W/Tools/BalanceLadder/MeasureCell.sh" K4S3 no K4S3:H3S3 K4S3b:H3S3
log "K4 $(PROJ="$W" bash "$W/Tools/BalanceLadder/JudgeCell.sh" K4S3+F4S3 60 60 S)"
PROJ="$W" PAR=1 SIMARGS="-BotSimDilation=1" STALL=3000 bash "$W/Tools/BalanceLadder/MeasureCell.sh" K1S3 no K1S3:H3S3 K1S3b:H3S3 K1S3c:H3S3 K1S3cb:H3S3
log "K1 $(PROJ="$W" bash "$W/Tools/BalanceLadder/JudgeCell.sh" K1S3+K1S3c 60 60 S)"
log "done k_queue"
