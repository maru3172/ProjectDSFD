#!/bin/bash
# 12-18 11:56: partner re-measurement with sight 2000 (tmp/p120ts2/run.sh, 960 runs, 2 editors), then release the
# balance queue (queue103 waits on hold-queue103) for S4-S5.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
echo "$(date +%m-%d\ %H:%M) partner re-measurement (sight 2000) started; queue103 held" >> "$L/queue.log"
cd /c/Users/maru3/.claude/jobs/f496cd75/tmp/p120ts2 && bash run.sh
echo "$(date +%m-%d\ %H:%M) partner re-measurement (sight 2000) done; releasing queue103 (S4-S5)" >> "$L/queue.log"
rm -f "$L/hold-queue103"
