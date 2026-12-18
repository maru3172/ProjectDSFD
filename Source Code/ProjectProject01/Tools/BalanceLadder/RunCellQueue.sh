#!/bin/bash
# usage: RunCellQueue.sh <cell list file>
# Measures each listed cell for 120 games after a value change: T (changed values, 60 = <T> + <T>b) then R (same values,
# another 60), judged on the 120 together (the first 60 alone is written for reference). The first measurement builds and
# runs the unit tests (BUILD_FIRST=no skips that); a failure there stops the queue.
# Cell list: one line per cell "<cell> <T id> <R id> <config> <target> <M|P|S>", '#' starts a comment, e.g.
#   M1 T5M1 R4M1 M1S3 80 M
#   S5 T20S5 R7S5 H3S5 30 S
# Before each measurement it waits until no editor/compiler runs here and (WAIT_CI=yes, default) no Unreal build check
# of this repository is open on GitHub, as this PC can be a build runner (WAIT_IDLE=no / WAIT_CI=no skip those waits). Results: one line per cell in $STATE/queue.log,
# $STATE/<T>.result and $STATE/<T>+<R>.result, and $STATE/confirm-<cell>.id = <T>.
. "$(dirname "$0")/Common.sh"
LIST="$1"; [ -f "$LIST" ] || { echo "usage: RunCellQueue.sh <cell list file>"; exit 1; }
ciopen(){ (cd "$ROOT" && "$GH" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
quiet(){ if [ "${WAIT_CI:-yes}" = yes ]; then until [ "$(ciopen)" = "0" ]; do sleep 60; done; fi
  if [ "${WAIT_IDLE:-yes}" = yes ]; then
    for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done; sleep 20; done
  fi; }
cells=$(grep -cE '^[MPS][1-5] ' "$LIST")
echo "$(date +%m-%d\ %H:%M) start RunCellQueue $(basename "$LIST") ($cells cells, 120 games each)" >> "$STATE/queue.log"
first=${BUILD_FIRST:-yes}
while read -r cell t r conf tgt side; do
  case "$cell" in ''|\#*) continue;; esac
  for id in $t $r; do
    quiet
    PAR=${PAR:-2} bash "$TOOLS/MeasureCell.sh" "$id" "$first" "$id:$conf" "${id}b:$conf"
    if [ "$(cat "$STATE/job-$id.done" 2>/dev/null)" != ok ]; then
      echo "$(date +%m-%d\ %H:%M) $id FAILED: $(tail -3 "$STATE/job-$id.out" | tr '\n' ' ')" >> "$STATE/queue.log"
      [ "$first" = yes ] && { echo "$(date +%m-%d\ %H:%M) RunCellQueue stopped (build or unit tests failed)" >> "$STATE/queue.log"; exit 1; }
      continue 2
    fi
    first=no
  done
  bash "$TOOLS/JudgeCell.sh" "$t" "$tgt" "$tgt" "$side" > "$STATE/$t.result"; date >> "$STATE/$t.result"
  bash "$TOOLS/JudgeCell.sh" "$t+$r" "$tgt" "$tgt" "$side" > "$STATE/$t+$r.result"; date >> "$STATE/$t+$r.result"
  echo "$t" > "$STATE/confirm-$cell.id"
  echo "$(date +%m-%d\ %H:%M) $cell 60 $(head -1 "$STATE/$t.result") | 120 $(head -1 "$STATE/$t+$r.result")" >> "$STATE/queue.log"
done < <(sed 's/\r$//' "$LIST")
echo "$(date +%m-%d\ %H:%M) done RunCellQueue $(basename "$LIST")" >> "$STATE/queue.log"
