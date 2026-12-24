#!/bin/bash
# Ablation summary (12-19): per switch and cell, rate of the switched-off 120 games vs the all-on baseline on the same build
# (TK 120) and vs the pooled 240 (TK + the same values on the unsplit code). Rates: M3 = survivor wins, S3 = mannequin wins.
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs"
cnt(){ local n=0 w=0; for d in "$@"; do read a b <<<"$(cat $d/*.log 2>/dev/null | tr -d '\000' | grep -a 'Display: \[BotSim\] Run=Ladder' | grep -av Unfinished | awk -v s=$S '{for(i=1;i<=NF;i++){if($i~/^Run=/)r=$i;if($i~/^Result=/)x=$i}; k[r]=x} END{n=0;w=0;for(q in k){n++;m=(k[q]=="Result=MannequinWin");if((s&&m)||(!s&&!m))w++}; print n, w}')"; n=$((n+a)); w=$((w+b)); done; echo "$w $n"; }
ci(){ awk -v w1=$1 -v n1=$2 -v w0=$3 -v n0=$4 'BEGIN{p1=w1/n1;p0=w0/n0;d=p1-p0;se=sqrt(p1*(1-p1)/n1+p0*(1-p0)/n0);lo=d-1.96*se;hi=d+1.96*se;printf "%+.1f [%+.1f ~ %+.1f]%s",100*d,100*lo,100*hi,(lo>0||hi<0)?" 뚜렷":""}'; }
names=(x "감각 공유" "온라인 적응" "유틸리티" "Steering" "4가지 모두 (A* 길찾기만)" "기존 A* (M3 엔진 BT · S3 A* 걷기)")
echo "| 끈 것 | 칸 | 끈 상태 120판 | 전부 켬 (같은 빌드 TK 120) | 차이 [95% 구간] | 전부 켬 240판 합침 | 차이 [95% 구간] |"
echo "|---|---|---|---|---|---|---|"
for k in 1 2 3 4 5 6; do for c in M3 S3; do
  S=0; [ $c = S3 ] && S=1
  read w1 n1 <<<"$(cnt AB$k$c AB$k${c}b AR$k$c AR$k${c}b)"; [ "$n1" -gt 0 ] || continue
  read w0 n0 <<<"$(cnt TK1$c TK1${c}b TK2$c TK2${c}b)"
  if [ $c = M3 ]; then read wu nu <<<"$(cnt T7M3 T7M3b R4M3 R4M3b)"; else read wu nu <<<"$(cnt R4S3 R4S3b R5S3 R5S3b)"; fi
  wp=$((w0+wu)); np=$((n0+nu))
  printf "| %s | %s | %d/%d = %.1f%% | %d/%d = %.1f%% | %s | %d/%d = %.1f%% | %s |\n" "${names[$k]}" "$c" $w1 $n1 $(awk -v a=$w1 -v b=$n1 'BEGIN{print 100*a/b}') $w0 $n0 $(awk -v a=$w0 -v b=$n0 'BEGIN{print 100*a/b}') "$(ci $w1 $n1 $w0 $n0)" $wp $np $(awk -v a=$wp -v b=$np 'BEGIN{print 100*a/b}') "$(ci $w1 $n1 $wp $np)"
done; done
