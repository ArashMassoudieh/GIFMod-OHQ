#!/bin/bash
# Translate and run every golden case, then compare. Usage: ./run_all.sh [case...]
source "$(dirname "$0")/../../tests/env.sh"; cd "$(dirname "$0")"; RUNS=${RUNS:-runs}
OHQ_RES=${OHQ_RES:-$REPO/external/OpenHydroQual/resources}
cases=${@:-$(ls $GOLDEN | grep -v "climate\|status")}
for c in $cases; do
  [ -f $GOLDEN/$c/run/model.json ] || continue
  mkdir -p $RUNS/$c
  python3 gfm2ohq.py ${TR_OPTS:---exact} $GOLDEN/$c/run/model.json $RUNS/$c/model.ohq 2> $RUNS/$c/translate_warnings.txt
  ( cd $RUNS/$c && timeout 1800 $OHQ_RUN $PWD/model.ohq $OHQ_RES $OHQ_RES/settings.json > run.log 2>&1 )
done
./score.sh $RUNS
