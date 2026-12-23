#!/bin/bash
# 12-19: every condition against the A*-only run (ablation 5) and the existing AI (ablation 6, M3 only), from data already
# measured - no new games. Rates: M3 = survivor wins, S3 = mannequin wins. Differences = condition - reference, 95% intervals.
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs"
cnt(){ local n=0 w=0; for d in "$@"; do read a b <<<"$(cat $d/*.log 2>/dev/null | tr -d '\000' | grep -a 'Display: \[BotSim\] Run=Ladder' | grep -av Unfinished | awk -v s=$S '{for(i=1;i<=NF;i++){if($i~/^Run=/)r=$i;if($i~/^Result=/)x=$i}; k[r]=x} END{n=0;w=0;for(q in k){n++;m=(k[q]=="Result=MannequinWin");if((s&&m)||(!s&&!m))w++}; print n, w}')"; n=$((n+a)); w=$((w+b)); done; echo "$w $n"; }
ci(){ [ "$4" -gt 0 ] || { echo "—"; return; }; awk -v w1=$1 -v n1=$2 -v w0=$3 -v n0=$4 'BEGIN{p1=w1/n1;p0=w0/n0;d=p1-p0;se=sqrt(p1*(1-p1)/n1+p0*(1-p0)/n0);lo=d-1.96*se;hi=d+1.96*se;printf "%+.1f [%+.1f ~ %+.1f]%s",100*d,100*lo,100*hi,(lo>0||hi<0)?" 뚜렷":""}'; }
pct(){ [ "$2" -gt 0 ] && awk -v a=$1 -v b=$2 'BEGIN{printf "%d/%d = %.1f%%",a,b,100*a/b}' || echo "—"; }
names=(x "감각 공유만 끔" "온라인 적응만 끔" "유틸리티만 끔" "Steering만 끔" "4가지 모두 끔 (A*만)" "기존 A* (M3 엔진 BT · S3 A* 걷기)")
echo "| 조건 | 칸 | 승률 | vs 우리 전부(TK) | vs A*만 | vs 기존 AI |"
echo "|---|---|---|---|---|---|"
for c in M3 S3; do
  S=0; [ $c = S3 ] && S=1
  read wt nt <<<"$(cnt TK1$c TK1${c}b TK2$c TK2${c}b)"; read wa na <<<"$(cnt AB5$c AB5${c}b AR5$c AR5${c}b)"; read we ne <<<"$(cnt AB6$c AB6${c}b AR6$c AR6${c}b)"
  printf "| 우리 전부 (TK) | %s | %s | — | %s | %s |\n" $c "$(pct $wt $nt)" "$(ci $wt $nt $wa $na)" "$(ci $wt $nt $we $ne)"
  for k in 1 2 3 4 5 6; do read w n <<<"$(cnt AB$k$c AB$k${c}b AR$k$c AR$k${c}b)"; [ "$n" -gt 0 ] || continue
    printf "| %s | %s | %s | %s | %s | %s |\n" "${names[$k]}" $c "$(pct $w $n)" "$(ci $w $n $wt $nt)" "$([ $k = 5 ] && echo — || ci $w $n $wa $na)" "$([ $k = 6 ] && echo — || ci $w $n $we $ne)"; done
done
