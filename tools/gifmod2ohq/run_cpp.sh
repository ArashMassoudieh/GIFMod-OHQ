#!/bin/bash
# Imports every golden .GIFM with the C++ reader (ohq_run, src/legacy.cpp),
# runs it with the app's run pass, and scores it against GIFMod's own output.
#   RES=<merged resources dir> OHQ_RUN=<ohq_run binary> ./run_cpp.sh [case...]
cd "$(dirname "$0")"
RES=${RES:-/root/src/GIFMod-OHQ/build/resources}
OHQ_RUN=${OHQ_RUN:-/tmp/ohqrun2/ohq_run}
GOLDEN=${GOLDEN:-/root/work/golden}
for c in ${@:-$(ls $GOLDEN | grep -v climate)}; do
  [ -f $GOLDEN/$c/run/model.GIFM ] || continue
  d=runs_cpp/$c; mkdir -p $d; cp $GOLDEN/$c/run/model.GIFM $d/
  ( cd $d && timeout 1800 $OHQ_RUN $PWD/model.GIFM $RES $RES/settings.json > run.log 2>&1 )
done
./score.sh runs_cpp
