#!/bin/bash
# Experiments: soil_column gets two more experiments (pond storage 0.3 and a
# slower soil layer; pond storage 0.1), is saved as .GIFM, run by legacy GIFMod
# and by the app per experiment, and the results compared. Then the file is
# re-saved unchanged (each experiment must re-import identically) and one
# experiment is removed.
#   RES=<merged resources> OHQ_RUN=<ohq_run> LEGACY=<gifmod_headless> ./test_experiments.sh
RES=${RES:-/root/src/GIFMod-OHQ/build/resources}
OHQ_RUN=${OHQ_RUN:-/tmp/ohqrun2/ohq_run}
LEGACY=${LEGACY:-/root/work/headless/gifmod_headless}
GOLDEN=${GOLDEN:-/root/work/golden}
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d); cd $W; fail=0
cp $GOLDEN/soil_column/run/model.GIFM a.GIFM
$OHQ_RUN $W/a.GIFM $RES $RES/settings.json --add-experiment - --set "Pond:Storage=0.3" --set "Soil Column (5):ks=0.05" \
    --add-experiment experiment1 --set "Pond:Storage=0.1" --save-gifm $W/b.GIFM > save.log 2>&1 || { echo "save failed"; exit 1; }
timeout 900 $LEGACY --model $W/b.GIFM --out $W/legacy > legacy.log 2>&1
for e in 1 2 3; do
  mkdir -p app$e; cp b.GIFM app$e/
  (cd app$e && $OHQ_RUN $W/app$e/b.GIFM $RES $RES/settings.json --experiment experiment$e > run.log 2>&1)
  python3 $HERE/compare.py legacy/hydro_output_experiment$e.txt app$e/output.txt > app$e/compare.txt
  printf "experiment$e vs legacy GIFMod:"
  for k in S H Q; do awk -v k=$k 'NR>1 && substr($1,1,1)==k {r=$(NF-1); if (r+0>m+0) m=r} END {printf "  %s nrmse %-9s", k, m+0}' app$e/compare.txt; done; echo
done
$OHQ_RUN $W/b.GIFM $RES $RES/settings.json --save-gifm $W/c.GIFM > resave.log 2>&1
for e in 1 2 3; do for f in b c; do mkdir -p rt_$f$e; cp $f.GIFM rt_$f$e/
  $OHQ_RUN $W/rt_$f$e/$f.GIFM $RES $RES/settings.json --experiment experiment$e --save-json /dev/null > /dev/null 2>&1; done
  if diff -q rt_b$e/b.imported.ohq rt_c$e/c.imported.ohq > /dev/null; then echo "experiment$e re-save: ok"; else echo "experiment$e re-save: DIFFERS"; fail=1; fi
done
$OHQ_RUN $W/b.GIFM $RES $RES/settings.json --remove-experiment experiment2 --save-gifm $W/d.GIFM > remove.log 2>&1
timeout 900 $LEGACY --model $W/d.GIFM --out $W/legacy_d > legacy_d.log 2>&1
r=$(ls legacy_d | grep hydro_output | tr '\n' ' ')
[ "$r" = "hydro_output_experiment1.txt hydro_output_experiment3.txt " ] && echo "remove experiment2: ok" || { echo "remove experiment2: got $r"; fail=1; }
echo "work folder: $W"
exit $fail
