#!/bin/bash
# 12-18 11:0x: replaces partner_first.sh/both.sh. both.sh waited for "no editor" before the no-look-back stage, but the
# early-started long_simple editor kept it waiting (only 1 editor from 10:41). Run nl/run.sh now (long_reactive at once,
# the short routes after long_simple), then log done and resume the balance queue (S4-S5) as before.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
cd /c/Users/maru3/.claude/jobs/f496cd75/tmp/p120ts/nl && bash run.sh
until grep -q "long_simple exit" /c/Users/maru3/.claude/jobs/f496cd75/tmp/p120ts/nl/progress.txt; do sleep 20; done
echo "$(date +%m-%d\ %H:%M) partner re-measurement vs TwoStage done" >> "$L/queue.log"
while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; do sleep 20; done
cd "$L" && exec bash queue103.sh
