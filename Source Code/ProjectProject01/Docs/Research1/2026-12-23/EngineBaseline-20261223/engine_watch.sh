#!/bin/bash
# Alert (exit) when a running measurement log has not changed for 10 minutes, or when the rear queue and the refill are done.
T="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Research1/EngineBaseline-20261223"
while true; do
  if grep -q "refill done" "$T/progress.txt" 2>/dev/null; then echo "ALL DONE"; tail -4 "$T/progress.txt"; exit 0; fi
  now=$(date +%s)
  for f in "$T"/rear_*.log "$T"/look_long_basic_b.log; do
    [ -f "$f" ] || continue; n=$(basename "$f" .log); grep -q " $n exit" "$T/progress.txt" 2>/dev/null && continue
    age=$(( now - $(stat -c %Y "$f") )); [ $age -gt 600 ] && { echo "STALL $n log unchanged for ${age}s"; exit 1; }
  done
  sleep 60
done
