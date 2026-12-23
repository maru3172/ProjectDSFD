#!/bin/bash
# usage: apply_v2.sh <repo dir> <branch> <area> <path under Docs/Research1>...  (replaces those folders with the v2 copies, commits, pushes)
D="$1"; B="$2"; A="$3"; shift 3
V="$CLAUDE_JOB_DIR/tmp/v2"; R="Source Code/ProjectProject01/Docs/Research1"; G="git -C $D -c core.longpaths=true"
cd "$D" || exit 1
[ "$(git -C "$D" branch --show-current)" = "$B" ] || $G switch -q "$B" || exit 1
[ -z "$($G status --porcelain -- "$R" | grep -v '^??')" ] || { echo "dirty $B"; exit 1; }
for p in "$@"; do rm -rf "$R/$p"; mkdir -p "$(dirname "$R/$p")"; cp -r "$V/$p" "$R/$p"; $G add -A -f -- "$R/$p" 2>&1 | grep -v "LF will be"; done
s="docs($A): Keep every result file and line"; [ ${#s} -le 50 ] || s="docs($A): Keep all result files and lines"; [ ${#s} -le 50 ] || s="docs($A): Re-preserve result data"
printf '%s\n\n%s\n%s\n%s\n%s\n' "$s" "The first preserve script dropped .result, .sh and .out files, the run" "user folders (layout SVGs, screenshots, logs) and result lines with" "tags it did not list. preserve2.js copies every text or image file up" "to 2 MB and keeps the head, tail and all tagged lines of bigger logs." > "$CLAUDE_JOB_DIR/tmp/m_v2"
$G commit -q -F "$CLAUDE_JOB_DIR/tmp/m_v2" && echo "$B: $($G log --oneline -1) | ${#s}" && git -C "$D" push -q origin "$B" 2>&1 | grep -v "^remote:" | tail -1
