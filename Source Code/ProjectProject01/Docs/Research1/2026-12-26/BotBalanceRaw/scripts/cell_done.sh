#!/bin/bash
# After a cell of the final check: log text from stdin, commit, sync to the PR branch, upload its raw logs, fill the PR table.
# usage: cell_done.sh <cell> <PR table text> <commit subject> <archive> <folder>... < log text
cd /c/DSFD/ProjectDSFD || exit 1; T="$(cygpath "$CLAUDE_JOB_DIR")/tmp"; W="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01"
c=$1 t=$2 s=$3 a=$4; shift 4; [ ${#s} -le 50 ] || { echo "subject ${#s} > 50"; exit 1; }; F="Source Code/ProjectProject01/Docs/WorkLogs/2026-12-20_밸런스_새조건_15칸_측정.md"; cat >> "$F"
git add "$F"; git commit -q -m "$s" 2>/dev/null || { echo "commit failed"; exit 1; }; bash "$T/sync_log.sh" "$s" 2>&1 | grep -v "^warning" | tail -1; bash "$T/upload_raw.sh" "$a" "$W/Saved/Logs" "$@" 2>&1 | tail -1
M="$(cygpath -m "$T")/pr_mc.md"; node "$T/pr_cell.js" "$M" "$c" "$t"; gh pr edit 164 --body-file "$M" >/dev/null 2>&1 || echo "PR edit failed"; gh pr view 164 --json body --jq '.body' 2>/dev/null | grep -cF "$t" | sed 's/^/PR rows with the new text: /'
