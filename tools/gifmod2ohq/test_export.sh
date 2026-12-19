#!/bin/bash
# Exports every golden .GIFM to a plain .ohq with the app (File > Export to
# OpenHydroQual), runs the export with stock OpenHydroQual resources and no
# GIFMod run pass, and scores it against GIFMod's own output.
#   APP=<GIFMod binary> OHQ_RES=<stock OHQ resources> OHQ_RUN=<ohq_run> ./test_export.sh [case...]
cd "$(dirname "$0")"
APP=${APP:-/root/src/GIFMod-OHQ/build/GIFMod}
OHQ_RES=${OHQ_RES:-/root/src/GIFMod-OHQ/external/OpenHydroQual/resources}
OHQ_RUN=${OHQ_RUN:-/tmp/ohqrun2/ohq_run}
GOLDEN=${GOLDEN:-/root/work/golden}
for c in ${@:-$(ls $GOLDEN | grep -v climate)}; do
  [ -f $GOLDEN/$c/run/model.GIFM ] || continue
  d=$PWD/runs_export/$c; rm -rf $d; mkdir -p $d; cp $GOLDEN/$c/run/model.GIFM $d/
  QT_QPA_PLATFORM=offscreen timeout 600 $APP $d/model.GIFM --export-ohq $d/model.ohq > $d/export.log 2>&1 || echo "$c: export failed"
  ( cd $d && timeout 1800 $OHQ_RUN $d/model.ohq $OHQ_RES $OHQ_RES/settings.json > run.log 2>&1 ) || echo "$c: run failed"
done
./score.sh runs_export
