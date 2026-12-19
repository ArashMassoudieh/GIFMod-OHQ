#!/bin/bash
# Env: RES, OHQ_RUN, LEGACY, GOLDEN (see tests/wq/run_case.sh)
HERE=$(cd "$(dirname "$0")" && pwd)
RES=${RES:-$HERE/../../build/resources}; OHQ_RUN=${OHQ_RUN:-ohq_run}; LEGACY=${LEGACY:-gifmod_headless}
GOLDEN=${GOLDEN:-/root/work/golden}
W=$(mktemp -d); cd $W
cp $GOLDEN/soil_column/run/model.GIFM a.GIFM
$OHQ_RUN $W/a.GIFM $RES $RES/settings.json --set "Soil Column (1):Storage=0.04" --set "Soil Column (2):Storage=0.04" \
  --add-experiment - --set "Soil Column (1):Storage=0.035" --set "Soil Column (2):Storage=0.03" --save-gifm $W/truth.GIFM > /dev/null 2>&1
(cd "$(dirname "$(command -v $LEGACY)")" && timeout 900 $LEGACY --model $W/truth.GIFM --out $W/lt > $W/lt.log 2>&1)
python3 - "$W" "$HERE/../../tools/gifmod2ohq" <<'PY'
import sys, json
W, tools = sys.argv[1], sys.argv[2]
sys.path.insert(0, tools)
from compare import read_pairs
for e in (1, 2):
    s = read_pairs(f'{W}/lt/hydro_output_experiment{e}.txt')['H_Soil Column (3)']
    with open(f'{W}/obs_exp{e}.txt', 'w') as f:
        f.write('names, H3\n')
        for t, v in s[2::4]: f.write(f'{t}, {v}\n')
ops = json.load(open(f'{tools}/../../tests/calibration/patch.json'))
for o in ops:
    if o.get('new', {}).get('Type') == 'Observation':
        o['props']['observed_data'] = o['props']['observed_data'].replace('/root/work/calib', W)
json.dump(ops, open(f'{W}/patch.json', 'w'))
PY
$OHQ_RUN --patch-gifm $W/truth.GIFM $W/patch.json $W/calib.GIFM $RES || exit 1
$OHQ_RUN $W/calib.GIFM $RES $RES/settings.json --optimize 2>&1 | grep -E "^parameter Ks|^misfit" | sort -u
echo "work folder: $W"
