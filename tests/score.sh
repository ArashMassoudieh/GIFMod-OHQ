#!/bin/bash
# score.sh RUNS_DIR: one line per case with the worst NRMSE and max error
# (relative to the series' scale) for storage S, head H and flow Q against
# legacy GIFMod's run in $GOLDEN.
source "$(dirname "$0")/env.sh"
R=$1
for c in $(ls $R); do
  [ -f $R/$c/output.txt ] || continue
  python3 $REPO/tools/gifmod2ohq/compare.py $GOLDEN/$c/run/hydro_output_experiment1.txt $R/$c/output.txt > $R/$c/compare.txt
  printf "%-26s" $c
  for k in S H Q; do awk -v k=$k 'NR>1 && substr($1,1,1)==k {n++; r=$(NF-1); if (r+0>m+0) m=r; x=$NF; if (x+0>mx+0) mx=x} END {printf "  %s(%2d) nrmse %-8s max %-8s", k, n, m+0, mx+0}' $R/$c/compare.txt; done; echo
done
