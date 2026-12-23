# measure-only queue, one cell (60 runs) at a time: waits for the running P1 to finish, then S3/P4 rechecks, then P2 P3 P5 S4
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts"
until [ -f "$L/T2P1.result" ]; do sleep 60; done
while tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; do sleep 30; done
for j in "R1 S3 H3S3" "R1 P4 P4S3" "T2 P2 P2S3" "T2 P3 P3S3" "T2 P5 P5S3" "T2 S4 H3S4"; do
  set -- $j; bash "$L/one.sh" $1 $2 $3; echo "$1$2 $(head -1 "$L/$1$2.result")" >> "$L/queue.log"
done
echo done >> "$L/queue.log"
