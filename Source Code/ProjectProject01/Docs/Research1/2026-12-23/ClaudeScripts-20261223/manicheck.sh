# For each branch: every MANIFEST.tsv row with handling "copied" must exist in the branch tree.
for b in "$@"; do
  miss=0; tot=0
  for m in $(git ls-tree -r --name-only "origin/$b" | grep "Docs/Research1/.*/MANIFEST.tsv$"); do
    d=$(dirname "$m")
    while IFS=$'\t' read -r p bytes sha h; do
      [ "$p" = path ] && continue
      case "$h" in copied*) tot=$((tot+1)); git cat-file -e "origin/$b:$d/$p" 2>/dev/null || { miss=$((miss+1)); echo "  missing $d/$p" >> "$CLAUDE_JOB_DIR/tmp/manimiss-${b//\//_}.txt"; };; esac
    done < <(git show "origin/$b:$m" | tr -d '\r')
  done
  echo "$b copied=$tot missing=$miss"
done
