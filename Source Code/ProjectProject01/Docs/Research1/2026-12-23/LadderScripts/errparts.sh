# Error parts from existing logs (12-08): unfinished games per measurement, and editor-instance difference (par-0 vs par-1 logs of
# the same measurement half). Usage: errparts.sh <measurement>...   S cells: mannequin wins, M/P: survivor wins.
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs"
for m in "$@"; do S=0; case $m in *S[1-5]) S=1;; esac
  for f in $m/*.log ${m}b/*.log; do [ -f "$f" ] || continue
    tr -d '\000' < "$f" | grep -a "Display: \[BotSim\] Run=Ladder" | awk -v s=$S -v f="$f" -v m=$m '{u=($0~/Unfinished/);w=0;if(!u){w=($0~/Result=MannequinWin/);if(!s)w=!w}; n++;U+=u;W+=w} END{e=(f~/-1\.log$/)?1:0; printf "%s %s %d %d %d\n",m,e,n,U,W}'
  done
done
