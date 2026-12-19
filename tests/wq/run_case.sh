#!/bin/bash
# Water-quality check against legacy GIFMod.
#   run_case.sh <case dir> [base .GIFM]
# The case dir holds patch.json (edits applied to the base model, see
# legacy::PatchGifm) or a model.GIFM. Runs legacy GIFMod (headless harness)
# and the OHQ engine, then scores water quality and hydraulics.
# Env: RES (app resources dir), OHQ_RUN (ohq_run binary),
#      LEGACY (gifmod_headless binary), GOLDEN (folder of base models).
HERE=$(cd "$(dirname "$0")" && pwd); TOOLS=$HERE/../../tools/gifmod2ohq
RES=${RES:-$HERE/../../build/resources}
OHQ_RUN=${OHQ_RUN:-ohq_run}
LEGACY=${LEGACY:-gifmod_headless}
GOLDEN=${GOLDEN:-/root/work/golden}
d=$(cd "$1" && pwd)
base=${2:-$GOLDEN/$(cat $d/base 2>/dev/null)/run/model.GIFM}
cd $d
# "@CASE@" in patch.json stands for this case folder (legacy GIFMod needs
# absolute paths for data files such as a crop-coefficient series).
if [ -f patch.json ]; then
  sed "s#@CASE@#$d#g" patch.json > patch.resolved.json
  $OHQ_RUN --patch-gifm $base patch.resolved.json $PWD/model.GIFM $RES || exit 1
fi
rm -rf legacy; mkdir -p legacy
(cd "$(dirname "$(command -v $LEGACY)")" && timeout 1800 $LEGACY --model $d/model.GIFM --out $d/legacy > $d/legacy.log 2>&1)
timeout 1800 $OHQ_RUN $d/model.GIFM $RES $RES/settings.json > run.log 2>&1
grep -i "warn\|not translated\|left out\|error" run.log | head
python3 $TOOLS/compare_wq.py legacy output.txt > compare_wq.txt
python3 $TOOLS/compare.py legacy/hydro_output_experiment1.txt output.txt > compare_hydro.txt
head -6 compare_wq.txt
