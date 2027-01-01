#!/bin/bash
# Puts the newest balance work logs from Fix/BotBalanceF6 into the draft PR branch: sync_log.sh "<commit subject>"
cd /c/DSFD/ProjectDSFD || exit 1; T="$(cygpath "$CLAUDE_JOB_DIR")/tmp"; NB=Fix/MannequinCount; P="Source Code/ProjectProject01/Docs/WorkLogs"; s="$1"; [ ${#s} -le 50 ] || { echo "subject too long ${#s}"; exit 1; }
git fetch -q origin; export GIT_INDEX_FILE="$T/sl.index"; rm -f "$GIT_INDEX_FILE"; git read-tree "$NB"; for f in 2026-12-20_밸런스_새조건_15칸_측정.md 2026-12-25_밸런스_오차율_계산방식.md 2026-12-26_밸런스_정리.md; do git update-index --add --cacheinfo "100644,$(git rev-parse "Fix/BotBalanceF6:$P/$f"),$P/$f"; done; TREE=$(git write-tree); unset GIT_INDEX_FILE
[ "$TREE" = "$(git rev-parse "$NB^{tree}")" ] && { echo "logs already in the PR"; exit 0; }; N=$(git commit-tree "$TREE" -p "$NB" -m "$s"); git update-ref "refs/heads/$NB" "$N"; git push -q origin "$NB" 2>&1 | grep -v "^remote:" | tail -1; git -c core.quotepath=false diff --stat=120 "$NB~1" "$NB" | cat
