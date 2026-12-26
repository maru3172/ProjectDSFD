#!/bin/bash
# 12-26 lossless pack of balance logs: one .tar.xz per round plus MANIFEST.tsv (archive, file, bytes, sha256).
O="/c/Users/USER/.claude/jobs/f496cd75/tmp/raw/out"; MF="$O/MANIFEST.tsv"; printf 'archive\tfile\tbytes\tsha256\n' > "$MF"
pack(){ # <archive> <dir> <folder/file names...>
  local a=$1 d=$2; shift 2; cd "$d" || return 1; local have=(); for n in "$@"; do [ -e "$n" ] && have+=("$n"); done
  [ ${#have[@]} -gt 0 ] || { echo "$a: nothing"; return; }
  find "${have[@]}" -type f -print0 | sort -z | while IFS= read -r -d '' f; do printf '%s\t%s\t%s\t%s\n' "$a" "$f" "$(stat -c %s "$f")" "$(sha256sum "$f" | cut -c1-64)"; done >> "$MF"
  nice tar --force-local -cJf "$O/$a.tar.xz" "${have[@]}" && echo "$a ${#have[@]} folders $(du -k "$O/$a.tar.xz" | cut -f1) KB"
}
L="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/Logs"; X="/c/Users/USER/AppData/Local/Temp/ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1/Source Code/ProjectProject01/Saved/Logs"
cd "$L"; for r in 1 2 3 4 5; do for s in M P S; do n=(F$r$s[1-5]*); [ -e "${n[0]}" ] && pack "F$r$s" "$L" "${n[@]}"; done; done
pack R5_Z25 "$L" R5M3 R5M3b R5P1 R5P1b R5P2 R5P2b R5S4 R5S4b Z25S1
cd "$L"; pack G6P "$L" G6P*; cd "$L"; pack G6S "$L" G6S*
cd "$X"; pack G7_G8 "$X" G7S3* G8S3*; cd "$X"; pack K4_K1 "$X" K4S3* K1S3*
cd "$X"; pack F9_S3_M3_P1 "$X" F9S3* F9M3* F9P1*
echo done
