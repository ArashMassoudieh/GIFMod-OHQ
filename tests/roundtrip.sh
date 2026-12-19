#!/bin/bash
# Saving to .GIFM: every golden model is imported, written back with no
# changes, and imported again; the two imports must be identical.
#   ./roundtrip.sh   (settings: env.sh)
source "$(dirname "$0")/env.sh"
W=$(mktemp -d); fail=0
for c in $(ls $GOLDEN | grep -v "climate\|status"); do
  [ -f $GOLDEN/$c/run/model.GIFM ] || continue
  mkdir -p $W/$c; cp $GOLDEN/$c/run/model.GIFM $W/$c/a.GIFM
  $OHQ_RUN $W/$c/a.GIFM $RES $RES/settings.json --save-gifm $W/$c/b.GIFM > $W/$c/log 2>&1
  $OHQ_RUN $W/$c/b.GIFM $RES $RES/settings.json --save-json /dev/null >> $W/$c/log 2>&1
  if diff -q $W/$c/a.imported.ohq $W/$c/b.imported.ohq > /dev/null; then echo "$c: ok"; else echo "$c: DIFFERS"; fail=1; fi
done
exit $fail
