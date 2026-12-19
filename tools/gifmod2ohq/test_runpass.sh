#!/bin/bash
# Checks the GIFMod app's run pass (GIFModApp/gifmodui.cpp PrepareForRun):
# connectors written with their stored (zero) values must give the same
# results as the translator's own resolve().
source "$(dirname "$0")/../../tests/env.sh"; cd "$(dirname "$0")"
OHQ_RES=${OHQ_RES:-$REPO/external/OpenHydroQual/resources}
for c in ${@:-soil_column 2d_vertical_soil 2d_impervious_catchment BioswaleWithoutPipe InfiltrationTrench ShallowPermeablePavement stream_sediment}; do
  d=runs_rawconn/$c; mkdir -p $d
  GFM_RAW_CONNECTORS=1 python3 gfm2ohq.py --exact $GOLDEN/$c/run/model.json $d/model.ohq 2> $d/translate_warnings.txt
  ( cd $d && timeout 1800 $OHQ_RUN $PWD/model.ohq $OHQ_RES $OHQ_RES/settings.json --gifmod-prepare > run.log 2>&1 )
  python3 - "$d/output.txt" "runs/$c/output.txt" <<'PY'
import sys
def load(p):
    L=open(p).read().splitlines(); h=L[0].split(',')
    rows=[list(map(float,l.split(','))) for l in L[1:] if l.strip()]
    return h,rows
h1,a=load(sys.argv[1]); h2,b=load(sys.argv[2])
cols={h:i for i,h in enumerate(h2)}
worst=(0,'')
n=min(len(a),len(b))
for i,h in enumerate(h1):
    if h not in cols or i%2==0: continue
    j=cols[h]; xa=[r[i] for r in a[:n]]; xb=[r[j] for r in b[:n]]
    s=max(abs(v) for v in xb) or 1
    e=max(abs(p-q) for p,q in zip(xa,xb))/s
    if e>worst[0]: worst=(e,h)
print('%-28s rows %d/%d  worst rel. diff %.2e  (%s)'%(sys.argv[1].split('/')[1],len(a),len(b),worst[0],worst[1]))
PY
done
