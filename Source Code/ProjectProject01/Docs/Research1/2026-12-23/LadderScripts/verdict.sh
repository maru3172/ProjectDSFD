# usage: verdict.sh <measurement>[+<measurement>...] <lo> <hi> <M|P|S>   e.g. verdict.sh R3S1 90 95 S   (rule: user, 2026-12-08)
# Confirm rule (user, 2026-12-11): a first 60 games out of band -> fix; in band (or within E) -> 60 more games with the
# same values (the next R number of that cell, R = no value change), then judge the two together:
# verdict.sh T14S2+R6S2 75 80 S. "+" sums every listed measurement (and its b half).
# Total error E = sqrt( SE^2 x max(1,PHI) + EU^2 + ED^2 + EX^2 )
#   SE = sqrt(p(1-p)/n), n = finished games in <m> and <m>b (both halves reuse Run01-30, counted separately)
#   PHI = 0.48  pooled variance of repeated same-setup measurements / binomial (15 measurements) -> max(1,PHI) = 1
#   EU  = u/(2(n+u)) x 100  unfinished games, worst case half-range (0 in all 22 measurements checked)
#   ED  = 1.5   editor-instance extra spread: par-0 vs par-1 halves, 22 pairs, SD 12.0 vs 11.2 expected -> per 60 games
#               (scaled by sqrt(60/n) for more games, 2026-12-11)
#   EX  = 0     code drift: only measurements on the final code are judged
# Verdict: in band, or out by <= E -> confirmed (real value recorded); beyond E -> fix.  S: mannequin wins, M/P: survivor wins.
cd "${LOGS:-/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs}"   # LOGS: other worktree logs (2026-12-10)
PHI=0.48; ED=1.5; EX=0
c1(){ cat $1/*.log 2>/dev/null | tr -d '\000' | grep -a "Display: \[BotSim\] Run=Ladder" | awk -v s=$2 '{for(i=1;i<=NF;i++){if($i~/^Run=/)r=$i;if($i~/^Result=/)x=$i}; k[r]=x; uf[r]=($0~/Unfinished/)} END{n=0;w=0;u=0;for(q in k){if(uf[q]){u++;continue};n++;m=(k[q]=="Result=MannequinWin");if((s&&m)||(!s&&!m))w++}; print n, w, u}'; }
S=0; [ "$4" = S ] && S=1
n=0; w=0; u=0
for m in $(echo "$1" | tr "+" " "); do read a b u1 <<<"$(c1 $m $S)"; read c d u2 <<<"$(c1 ${m}b $S)"; n=$((n+a+c)); w=$((w+b+d)); u=$((u+u1+u2)); done
awk -v n=$n -v w=$w -v u=$u -v lo=$2 -v hi=$3 -v m=$1 -v phi=$PHI -v ed=$ED -v ex=$EX 'BEGIN{q=w/n; p=100*q; se=100*sqrt(q*(1-q)/n); f=(phi>1)?phi:1;
 eu=100*u/(2*(n+u)); ed=ed*sqrt(60/n); E=sqrt(se*se*f+eu*eu+ed*ed+ex*ex); g=(p<lo)?lo-p:(p>hi)?p-hi:0;
 v=(g==0)?"in band -> confirmed":(g<=E)?"within E -> confirmed (real value recorded)":"beyond E -> fix";
 printf "%s %d/%d = %.1f%% (unfinished %d) band %d-%d | SE %.1f EU %.1f ED %.1f EX %.1f -> E %.1f | range %.1f~%.1f | gap %.1f | %s\n",m,w,n,p,u,lo,hi,se,eu,ed,ex,E,lo-E,hi+E,g,v}'
