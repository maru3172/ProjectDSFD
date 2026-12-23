# resumes the 15-cell x 60-run re-measure (skips runs already logged), then writes rm-result.txt
S="/c/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad"
A=""; for L in 1 2 3 4 5; do for c in M P S; do if [ $c = S ]; then cfg=H3S$L; else cfg=${c}${L}S3; fi; A="$A Z$c$L:$cfg Z$c${L}b:$cfg"; done; done
PAR=2 bash "$S/job2.sh" rm no $A
bash "$S/rmsum.sh" > "$S/rm-result.txt"; date >> "$S/rm-result.txt"; cat "$S/rm-result.txt"
