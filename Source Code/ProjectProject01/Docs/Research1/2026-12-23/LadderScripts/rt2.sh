# tuning round 2: M3 T[2] 0->30; M4 E[3] 6->5; M1 T[0] 75->60; M2 T[1] 30->20; one-human M1[] {.015,.2,.29,.4,.57} (P1,P2,P3,P5); S[3] .55->.58 (S4)
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
PAR=2 bash "$S/job2.sh" t2 yes T2M3:M3S3 T2M3b:M3S3 T2M4:M4S3 T2M4b:M4S3 T2M1:M1S3 T2M1b:M1S3 T2M2:M2S3 T2M2b:M2S3 T2P1:P1S3 T2P1b:P1S3 T2P2:P2S3 T2P2b:P2S3 T2P3:P3S3 T2P3b:P3S3 T2P5:P5S3 T2P5b:P5S3 T2S4:H3S4 T2S4b:H3S4
cat "$S/job-t2.out" | grep -vE "^ +1 Result=\{Success\}"; bash "$S/tsum.sh" T2 > "$S/t2-result.txt"; date >> "$S/t2-result.txt"; cat "$S/t2-result.txt"
