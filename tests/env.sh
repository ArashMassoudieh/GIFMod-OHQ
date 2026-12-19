# Shared settings for the test scripts. Source it; override any variable
# from the environment.
#   RES      merged resources folder of the app build (OHQ's + GIFMod's)
#   OHQ_RUN  command-line runner (tools/ohq_run)
#   LEGACY   legacy GIFMod headless driver (tools/legacy-harness); only the
#            checks that run legacy GIFMod need it
#   GOLDEN   legacy GIFMod reference runs (tools/legacy-harness/make_golden.sh)
#   GIFMOD_SRC  checkout of the legacy GIFMod repository (Python prototype,
#            gexpr cases and harness build only)
REPO=${REPO:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}
RES=${RES:-$REPO/build/resources}
OHQ_RUN=${OHQ_RUN:-$REPO/build/ohq_run/ohq_run}
LEGACY=${LEGACY:-gifmod_headless}
GOLDEN=${GOLDEN:-$REPO/build/golden}
GIFMOD_SRC=${GIFMOD_SRC:-$REPO/../GIFMod}
# Runs the legacy driver from its own folder (it reads formulas.txt and
# GIFModGUIPropList.csv from there).
legacy_run() { (cd "$(dirname "$(command -v "$LEGACY")")" && timeout ${LEGACY_TIMEOUT:-1800} "$(command -v "$LEGACY")" "$@"); }
export REPO RES OHQ_RUN LEGACY GOLDEN GIFMOD_SRC
