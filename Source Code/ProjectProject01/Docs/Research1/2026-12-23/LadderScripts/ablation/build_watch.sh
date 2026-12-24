#!/bin/bash
# 12-19 20:5x: record every minute whether a compile runs on this PC (PR build checks use this PC as the runner), so the
# ablation CPU/frame-cost figures can leave out the runs that overlapped a build. One line per state change.
A="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ablation"; last=""
while true; do
  if tasklist | grep -qiE "UnrealBuildTool|cl\.exe|link\.exe|UbaHost"; then s=build; else s=idle; fi
  [ "$s" != "$last" ] && echo "$(date +%m-%d\ %H:%M:%S) $s" >> "$A/build_windows.txt" && last=$s
  sleep 60
done
