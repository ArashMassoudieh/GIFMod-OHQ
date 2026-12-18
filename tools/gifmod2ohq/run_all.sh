#!/bin/bash
# Translate and run every golden case, then compare. Usage: ./run_all.sh [case...]
cd "$(dirname "$0")"; RUNS=${RUNS:-runs}
cases=${@:-$(ls /root/work/golden | grep -v climate)}
for c in $cases; do
  [ -f /root/work/golden/$c/run/model.json ] || continue
  mkdir -p $RUNS/$c
  python3 gfm2ohq.py ${TR_OPTS:---exact} /root/work/golden/$c/run/model.json $RUNS/$c/model.ohq 2> $RUNS/$c/translate_warnings.txt
  ( cd $RUNS/$c && timeout 1800 /root/work/ohqrun/build/ohq_run $PWD/model.ohq /root/src/OpenHydroQual/resources /root/src/OpenHydroQual/resources/settings.json > run.log 2>&1 )



done
./score.sh $RUNS
