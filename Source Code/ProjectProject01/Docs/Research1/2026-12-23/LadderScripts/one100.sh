# usage: [PAR=n] one100.sh <round> <cell> <config> : build + unit tests (via job2, no runs), then 100 runs = <N>, <N>b, <N>c (30 each) + <N>d (10); writes <N>.result
L="$(dirname "$0")"; S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
R=$1; C=$2; G=$3; N="$R$C"; P=${PAR:-2}
bash "$S/job2.sh" "$N" yes
grep -q ok "$S/job-$N.done" || { echo "$C build/test FAILED" > "$L/$N.result"; exit 1; }
for d in "$N:30" "${N}b:30" "${N}c:30" "${N}d:10"; do bash "$S/ladderPar.sh" "${d%%:*}" "$G" "$P" "${d##*:}" >> "$S/job-$N.out" 2>&1; done
bash "$L/tsum.sh" "$R" | grep "^$C " > "$L/$N.result"; date >> "$L/$N.result"
