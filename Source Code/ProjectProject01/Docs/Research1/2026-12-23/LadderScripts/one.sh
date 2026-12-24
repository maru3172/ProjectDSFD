# usage: one.sh <round> <cell> <config>   e.g. one.sh T3 M3 M3S3 : build + unit tests, then 60 runs (2 dirs x 30) on 2 editors, then a one-line 60-run result
L="$(dirname "$0")"; S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
R=$1; C=$2; G=$3; N="$R$C"
PAR=${PAR:-2} bash "$S/job2.sh" "$N" yes "$N:$G" "${N}b:$G"
bash "$L/tsum.sh" "$R" | grep "^$C " > "$L/$N.result"; date >> "$L/$N.result"; grep -E "FAIL|fail|stop" "$S/job-$N.out" >> "$L/$N.result"
