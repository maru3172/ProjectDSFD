#!/bin/bash
# Exit when queue.log gains a judgement, failure or done line after the given line count; print the new lines.
Q="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/queue.log"; N=$1
until tail -n +$((N+1)) "$Q" | grep -qE "f2-60|f2-120|FAILED|done f2_queue"; do sleep 60; done
tail -n +$((N+1)) "$Q"; echo "lines $(wc -l < "$Q")"
