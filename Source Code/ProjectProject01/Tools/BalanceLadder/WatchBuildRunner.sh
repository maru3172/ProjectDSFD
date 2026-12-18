#!/bin/bash
# usage: WatchBuildRunner.sh ["<scheduled task name>"]   (run in the background; loops forever)
# 2026-12-18: the self-hosted build runner on this PC stopped twice with a Ctrl+C-type exit (0xC000013A) and no known
# trigger. While it is offline, PR build checks stay queued and RunCellQueue (which waits for open checks) stalls.
# Every 3 minutes: if GitHub reports this repository's runner offline and no Runner.Listener runs here, start the
# runner's scheduled task again (Tools/BuildGuard/RegisterBuildRunner.ps1 registers it) and note it in $STATE/queue.log.
. "$(dirname "$0")/Common.sh"
TASK="${1:-GitHub Actions Runner (ProjectDSFD unreal)}"
while true; do
  s=$(cd "$ROOT" && "$GH" api "repos/{owner}/{repo}/actions/runners" --jq '.runners[0].status' 2>/dev/null)
  if [ "$s" = offline ] && ! tasklist | grep -qi "Runner.Listener"; then
    schtasks //Run //TN "$TASK" > /dev/null 2>&1
    echo "$(date +%m-%d\ %H:%M) WatchBuildRunner: runner was offline, scheduled task started again" >> "$STATE/queue.log"
  fi
  sleep 180
done
