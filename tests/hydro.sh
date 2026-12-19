#!/bin/bash
# Imports every golden .GIFM with the C++ reader (ohq_run, src/legacy.cpp),
# runs it with the app's run pass, and scores it against GIFMod's own output.
#   ./hydro.sh [case...]   (settings: env.sh; needs GOLDEN)
source "$(dirname "$0")/env.sh"
RUNS=${RUNS:-$REPO/build/test-runs/hydro}
for c in ${@:-$(ls $GOLDEN | grep -v "climate\|status")}; do
  [ -f $GOLDEN/$c/run/model.GIFM ] || continue
  d=$RUNS/$c; mkdir -p $d; cp $GOLDEN/$c/run/model.GIFM $d/
  ( cd $d && timeout 1800 $OHQ_RUN $PWD/model.GIFM $RES $RES/settings.json > run.log 2>&1 )
done
$REPO/tests/score.sh $RUNS
