#!/bin/bash
# Totals of the old-versus-new comparison over every run of a folder: shadow_report.sh <folder>
for f in "$1"/*-r*.log; do tr -d '\000' < "$f" | grep -aE "\[AiShadow\].*checks=" | grep -av "\[log\]" | sed -E 's/.*\[AiShadow\] (.*) checks=([0-9]+) different=([0-9]+).*/\1 \2 \3/' | tr -d '\r' | awk '{if($2>m[$1]){m[$1]=$2;d[$1]=$3}} END{for(k in m)print k,m[k],d[k]}'; done | awk '{c[$1]+=$2;d[$1]+=$3;C+=$2;D+=$3} END{for(k in c)printf "%-32s %9d checks %d different\n",k,c[k],d[k]; printf "%-32s %9d checks %d different\n","TOTAL",C,D}' | sort
