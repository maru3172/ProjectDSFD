# tuning round 1: two-human P[3] 7->8 (M4), E[2] 6->5 (M3); solo E[3] 7->8 (P4). build + unit tests + 60 runs each
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
PAR=2 bash "$S/job2.sh" t1 yes T1M3:M3S3 T1M3b:M3S3 T1M4:M4S3 T1M4b:M4S3 T1P4:P4S3 T1P4b:P4S3
cat "$S/job-t1.out" | grep -vE "^ +1 Result=\{Success\}"; bash "$S/tsum.sh" T1 > "$S/t1-result.txt"; date >> "$S/t1-result.txt"; cat "$S/t1-result.txt"
