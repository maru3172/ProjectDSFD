#!/bin/bash
# 12-18: the self-hosted runner was stopped twice by a Ctrl+C-type exit (task result 0xC000013A) at 00:40 and 02:35 with no
# known trigger. While it is offline, PR build checks stay queued and the balance queue (which waits for open checks) stalls.
# Every 3 minutes: if GitHub reports the runner offline and no Runner.Listener runs here, start the scheduled task again.
G="/c/Program Files/GitHub CLI/gh.exe"
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
while true; do
  s=$(cd /c/DSFD/ProjectDSFD && "$G" api repos/maru3172/ProjectDSFD/actions/runners --jq '.runners[0].status' 2>/dev/null)
  if [ "$s" = offline ] && ! tasklist | grep -qi "Runner.Listener"; then
    schtasks //Run //TN "GitHub Actions Runner (ProjectDSFD unreal)" > /dev/null 2>&1
    echo "$(date +%m-%d\ %H:%M) runner_watch: runner was offline, scheduled task started again" >> "$L/queue.log"
  fi
  sleep 180
done
