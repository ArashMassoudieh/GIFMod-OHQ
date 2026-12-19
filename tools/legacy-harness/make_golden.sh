#!/bin/bash
# Builds the legacy GIFMod reference runs the tests compare against: every
# shipped wizard template, with the parameters in tests/golden/<case>, run on
# the legacy engine. Climate files come from OpenHydroQual's Bioretention
# example (in the submodule).
#   LEGACY=<gifmod_headless> GIFMOD_SRC=<GIFMod checkout> GOLDEN=<out dir> ./make_golden.sh [case...]
# Defaults: tests/env.sh. Takes a few minutes (3 cases at a time).
source "$(dirname "$0")/../../tests/env.sh"
T=$GIFMOD_SRC/bindata/templates
CLIMATE=$REPO/external/OpenHydroQual/Examples/Bioretention
declare -A W=( [simple_pond]=Simple_pond.wiz [stream_sediment]=Stream_sediment.wiz
  [2d_impervious_catchment]=2d_impervious_catchment.wiz [2d_vertical_soil]=2d_vertical_soil.wiz
  [RainGarden]=RainGarden.wiz [BioswaleWithPipe]=BioswaleWithPipe.wiz
  [BioswaleWithoutPipe]=BioswaleWithoutPipe.wiz [InfiltrationTrench]=InfiltrationTrench.wiz
  [ShallowPermeablePavement]=ShallowPermeablePavement.wiz [soil_column]=soil_column.wiz )
mkdir -p "$GOLDEN"; : > "$GOLDEN/status.txt"
for c in ${@:-${!W[@]}}; do
  d=$GOLDEN/$c; rm -rf "$d"; mkdir -p "$d"
  sed "s#@CLIMATE@#$CLIMATE#g" "$REPO/tests/golden/$c/params.txt" > "$d/params.txt"
  # Two shipped wizards have criteria that always fail (see README), hence --novalidate.
  ( start=$(date +%s); legacy_run --wiz "$T/${W[$c]}" --params "$d/params.txt" --out "$d/run" --novalidate > "$d/out.txt" 2>&1
    echo "$c rc=$? secs=$(( $(date +%s)-start ))" >> "$GOLDEN/status.txt" ) &
  while [ $(jobs -r | wc -l) -ge 3 ]; do sleep 5; done
done
wait
cat "$GOLDEN/status.txt"
