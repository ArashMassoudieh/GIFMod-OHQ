#!/bin/bash
# Exports every golden .GIFM to a plain .ohq with the app (File > Export to
# OpenHydroQual), runs the export with stock OpenHydroQual resources and no
# GIFMod run pass, and scores it against GIFMod's own output.
#   ./export.sh [case...]   (settings: env.sh; APP = GIFMod binary, OHQ_RES = stock OHQ resources)
source "$(dirname "$0")/env.sh"
APP=${APP:-$REPO/build/GIFMod}
OHQ_RES=${OHQ_RES:-$REPO/external/OpenHydroQual/resources}
RUNS=${RUNS:-$REPO/build/test-runs/export}
for c in ${@:-$(ls $GOLDEN | grep -v "climate\|status")}; do
  [ -f $GOLDEN/$c/run/model.GIFM ] || continue
  d=$RUNS/$c; rm -rf $d; mkdir -p $d; cp $GOLDEN/$c/run/model.GIFM $d/
  QT_QPA_PLATFORM=offscreen timeout 600 $APP $d/model.GIFM --export-ohq $d/model.ohq > $d/export.log 2>&1 || echo "$c: export failed"
  ( cd $d && timeout 1800 $OHQ_RUN $d/model.ohq $OHQ_RES $OHQ_RES/settings.json > run.log 2>&1 ) || echo "$c: run failed"
done
$REPO/tests/score.sh $RUNS
