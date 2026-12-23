# prints per-cell 60-run win rate for the Z* re-measure (M,P: not MannequinWin; S: MannequinWin)
P=${1:-Z}
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs"
cnt() { cat $1/*.log 2>/dev/null | tr -d '\000' | grep -a "Display: \[BotSim\] Run=Ladder" | grep -av Unfinished | awk -v s=$2 '{for(i=1;i<=NF;i++){if($i~/^Run=/)r=$i;if($i~/^Result=/)res=$i}; k[r]=res} END{n=0;w=0;for(x in k){n++; m=(k[x]=="Result=MannequinWin"); if((s&&m)||(!s&&!m))w++}; print n, w}'; }
for L in 1 2 3 4 5; do for c in M P S; do s=0; [ $c = S ] && s=1
 read n1 w1 <<<"$(cnt $P$c$L $s)"; read n2 w2 <<<"$(cnt $P$c${L}b $s)"; read n3 w3 <<<"$(cnt $P$c${L}c $s)"; read n4 w4 <<<"$(cnt $P$c${L}d $s)"; n=$((n1+n2+n3+n4)); w=$((w1+w2+w3+w4))
 [ $n -gt 0 ] && echo "$c$L $w/$n $(awk -v w=$w -v n=$n 'BEGIN{printf "%.1f%%", 100*w/n}')"; done; done
