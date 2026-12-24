# 12-18 retune 1 (user: "15칸 다 맞추고 안 맞춘 부분만 조정한 뒤 바로 그 칸만 120판"): the out-of-band cells after the 120-game
# verdicts, changed with their main knobs (Docs/BalanceMainKnobs.md) in one build. Each cell: 120 games = T (value change, 60 = ID + IDb)
# then R (same values, 60), judged on the 120 together (the first 60 alone is logged for reference). Targets: single values,
# pass when |rate - target| <= E for 120 games. The first job builds (SafeBuild) and runs the unit tests.
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
G="/c/Program Files/GitHub CLI/gh.exe"
ciopen(){ (cd /c/DSFD/ProjectDSFD && "$G" run list --workflow unreal-build.yml --limit 10 --json status --jq '[.[] | select(.status != "completed")] | length' 2>/dev/null); }
quiet(){ until [ "$(ciopen)" = "0" ]; do sleep 60; done; for i in 1 2 3; do while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool|UbaHost|cl\.exe|link\.exe"; do sleep 20; done; sleep 20; done; }
echo "$(date +%m-%d\ %H:%M) start queue104 (retune 1: $(grep -cE '^[MPS][1-5] ' "$0") cells, 120 games each)" >> "$L/queue.log"
first=yes
while read -r cell t r conf tgt side; do
  [ -z "$cell" ] && continue
  for id in $t $r; do
    quiet
    PAR=2 bash "$L/job2.sh" "$id" "$first" "$id:$conf" "${id}b:$conf"
    if [ "$(cat "$L/job-$id.done" 2>/dev/null)" != ok ]; then echo "$(date +%m-%d\ %H:%M) $id FAILED: $(tail -3 "$L/job-$id.out" | tr '\n' ' ')" >> "$L/queue.log"; [ "$first" = yes ] && { echo "$(date +%m-%d\ %H:%M) queue104 stopped (build or unit tests failed)" >> "$L/queue.log"; exit 1; }; continue 2; fi
    first=no
  done
  bash "$L/verdict.sh" "$t" "$tgt" "$tgt" "$side" > "$L/$t.result"; date >> "$L/$t.result"
  bash "$L/verdict.sh" "$t+$r" "$tgt" "$tgt" "$side" > "$L/$t+$r.result"; date >> "$L/$t+$r.result"
  echo "$t" > "$L/confirm-$cell.id"
  echo "$(date +%m-%d\ %H:%M) $cell retune1 60 $(head -1 "$L/$t.result") | 120 $(head -1 "$L/$t+$r.result")" >> "$L/queue.log"
done <<'CELLS'
M1 T4M1 R3M1 M1S3 80 M
M3 T7M3 R4M3 M3S3 50 M
P1 T3P1 R3P1 P1S3 80 P
P2 T4P2 R3P2 P2S3 65 P
P3 T5P3 R3P3 P3S3 50 P
S1 T9S1 R6S1 H3S1 90 S
S4 T12S4 R5S4 H3S4 45 S
S5 T19S5 R6S5 H3S5 30 S
CELLS
echo "$(date +%m-%d\ %H:%M) done queue104" >> "$L/queue.log"
