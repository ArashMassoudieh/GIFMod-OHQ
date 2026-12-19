#!/bin/bash
# Runs every check. Settings: env.sh. Checks that compare with legacy GIFMod
# need GOLDEN (tools/legacy-harness/make_golden.sh) and LEGACY; they are
# skipped when those are missing. Full run: about 1.5 hours on 8 cores.
source "$(dirname "$0")/env.sh"
T=$REPO/tests
have_golden=0; [ -f "$GOLDEN/soil_column/run/model.GIFM" ] && have_golden=1
have_legacy=0; command -v "$LEGACY" > /dev/null && have_legacy=1
GEXPR=${GEXPR:-$(dirname "$OHQ_RUN")/test_gexpr}
section() { echo; echo "== $1"; }

section "GIFMod expression syntax (C++ port vs Python reference)"
$GEXPR $T/gexpr/cases.json | tail -1

if [ $have_golden = 0 ]; then echo; echo "No legacy reference runs in $GOLDEN: the remaining checks are skipped."; exit 0; fi
section "Hydraulics: 10 wizard models vs legacy GIFMod (worst NRMSE per kind)"
$T/hydro.sh
section "Save to .GIFM and reopen"
$T/roundtrip.sh
section "Export to OpenHydroQual, run in stock OpenHydroQual"
[ -x "${APP:-$REPO/build/GIFMod}" ] && $T/export.sh || echo "skipped: app not built"
if [ $have_legacy = 0 ]; then echo; echo "No legacy GIFMod driver (LEGACY): experiment, water-quality and calibration checks skipped."; exit 0; fi
section "Experiments (saved .GIFM run by legacy GIFMod)"
$T/experiments.sh
section "Water quality and evapotranspiration models"
for c in $T/wq/*/; do [ -f $c/patch.json ] || continue; printf "%-12s " $(basename $c); $T/wq/run_case.sh $c > /dev/null 2>&1
  awk 'NR>1 {if ($(NF-1)+0>m+0) {m=$(NF-1); s=$0}} END {printf "worst water-quality NRMSE %s  ", m+0}' $c/compare_wq.txt
  awk 'NR>1 && substr($1,1,1)=="S" {if ($(NF-1)+0>m+0) m=$(NF-1)} END {printf "worst storage NRMSE %s\n", m+0}' $c/compare_hydro.txt; done
section "Calibration across experiments"
$T/calibration/run.sh | tail -4
