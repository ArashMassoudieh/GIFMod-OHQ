# GIFMod on the OpenHydroQual engine

GIFMod's look and component set running on the OpenHydroQual (OHQ) engine,
for people who know GIFMod. It opens and saves legacy GIFMod `.GIFM` files,
and models can be exchanged with OpenHydroQual.

What carries over from GIFMod:

- Blocks: Soil, Pond, Storage, Catchment, Darcy and Stream, with GIFMod's
  equations, property names and defaults (soil textures included). One
  connector tool: the flow law comes from the two block types and their
  elevations, as in GIFMod.
- GIFMod's retention-curve lookup tables are used by default, so results stay
  close to old GIFMod runs. Each block and connector has a "Retention curve"
  setting to use the exact van Genuchten formulas instead.
- User expressions (head-storage, flow, area) in GIFMod syntax.
- Precipitation, inflow files, climate files and evapotranspiration: Penman,
  Priestley-Taylor, aerodynamic, time series, FAO-56 and transpiration based
  on moisture content or matric potential.
- Experiments: the toolbar box picks "All experiments" or one experiment; New,
  Copy from current and Remove current are on the toolbar and in the
  Experiments menu. A value changed under "All experiments" goes to every
  experiment. Run runs the experiment shown.
- Water quality: constituents, particles (single, dual and triple phase),
  sorption and exchange, reactions, build-up, external fluxes and settling.
- Inverse modeling: parameters, observations tied to experiments, genetic
  algorithm and MCMC, fitted across all experiments at once.
- Project Explorer and toolbar laid out like GIFMod's.

Left out: PID controllers and sensors (dropped), plant blocks and manholes
(GIFMod's released GUI has no way to create them; a file that has a plant
block opens with a warning and without that block), and constituent uptake by
evapotranspiration (warned about on import).

## Files

- `.GIFM`: File > Open and Save read and write legacy GIFMod files, every
  experiment included. Legacy GIFMod opens and runs what this app saves.
- File > Export to OpenHydroQual writes a plain `.ohq` model that stock
  OpenHydroQual opens and runs with the same results as this app (one `.ohq`
  per experiment). Next to it go `gifmod_components.json` (GIFMod's equations
  as an OHQ plugin), `<name>_gifmod_types.json` when the model needs
  model-specific types (lookup tables, user expressions, moisture stress), and
  any converted data files. Keep these together when you move the model.
  From the command line: `GIFMod model.GIFM --export-ohq model.ohq`.

## Layout

| Path | What |
|---|---|
| `external/OpenHydroQual` | OHQ as a git submodule (master; the GIFMod hooks were merged there on 2026-12-19) |
| `resources/gifmod_components.json` | GIFMod's governing equations as an ordinary OHQ plugin. This file is the source of truth: edit it by hand like any OHQ template. |
| `resources/GIFModGUIPropList.csv` | GIFMod's property list (labels, units, defaults), used to read and write `.GIFM` files |
| `src/` | App entry point, `.GIFM` reader and writer (`legacy.*`), run preparation (`gifmodui.*`), experiments, calibration across experiments, Project Explorer, GIFMod expression syntax (`gexpr.*`) |
| `tools/ohq_run/` | Command-line runner used by the tests (import, run, save, export, calibrate) |
| `tools/legacy-harness/` | Headless driver for legacy GIFMod, to make reference runs |
| `tools/gfm2json/` | Small reader that dumps a `.GIFM` file as JSON (for the Python converter) |
| `tools/gifmod2ohq/` | The first, Python converter and the generator that bootstrapped `gifmod_components.json`. Superseded by `src/legacy.cpp`; see its README. |
| `packaging/ubuntu/` | Ubuntu `.deb` build and release script, control template and desktop entry |
| `tests/` | Checks against legacy GIFMod (see below) |

## Build (Linux)

Needs Qt 6 (with Charts and SVG), Armadillo, GSL and OpenBLAS, the same as
OpenHydroQual. On Ubuntu 24.04:

```
sudo apt install g++ cmake qt6-base-dev qt6-charts-dev qt6-svg-dev \
    libarmadillo-dev libgsl-dev libopenblas-dev
git clone --recurse-submodules https://github.com/ArashMassoudieh/GIFMod-OHQ.git
cd GIFMod-OHQ
mkdir -p build && cd build
qmake6 ../GIFMod.pro CONFIG+=release && make -j$(nproc)
./GIFMod                      # or ./GIFMod model.GIFM
```

The build copies OHQ's resources and GIFMod's into `build/resources`. If you
cloned without `--recurse-submodules`, run `git submodule update --init`.

### Ubuntu package (.deb)

`packaging/ubuntu/build_deb.sh VERSION` builds a portable release (no
`-march=native`) in `build-deb/` and packages it as `gifmod_amd64.deb`, the
same way OpenHydroQual's `build_OHQ_and_push.sh` makes
`openhydroqual_amd64.deb`. It also needs `dpkg-dev`. The package installs to
`/opt/GIFMod` (resources next to the executable), adds `/usr/bin/gifmod` and a
desktop entry, and takes its library dependencies from `dpkg-shlibdeps`, so
build it on the Ubuntu release it is meant for (24.04).

```
packaging/ubuntu/build_deb.sh 2.0.0            # build gifmod_amd64.deb
packaging/ubuntu/build_deb.sh 2.0.0 --upload   # also upload to GitHub release v2.0.0 (gh)
sudo apt install ./gifmod_amd64.deb
```

`GITHUB_REPO` picks the repository the release goes to (default
`ArashMassoudieh/GIFMod-OHQ`).

The command-line runner and the expression test (needed only for the tests):

```
cmake -S tools/ohq_run -B build/ohq_run -DCMAKE_BUILD_TYPE=Release
cmake --build build/ohq_run -j$(nproc)
```

## Tests

`tests/run_all.sh` runs every check; settings are in `tests/env.sh` and can
be overridden from the environment. Most checks compare with legacy GIFMod,
so they need reference runs made with the old engine:

1. Build the legacy driver from a GIFMod checkout (Qt 5):
   `tools/legacy-harness/build.sh ../GIFMod` (see that folder's README).
2. Make the reference runs (a few minutes):
   `LEGACY=<path>/gifmod_headless GIFMOD_SRC=../GIFMod tools/legacy-harness/make_golden.sh`
   writes them to `build/golden`.
3. `LEGACY=<path>/gifmod_headless tests/run_all.sh`

Results on 2026-12-19, from reference runs made with `make_golden.sh`
(NRMSE = root-mean-square error over the series' range):

| Check | Script | Result |
|---|---|---|
| GIFMod expression syntax, C++ port vs Python reference | `test_gexpr` | 150 of 150 formulas match |
| Hydraulics, 10 wizard models vs legacy GIFMod | `tests/hydro.sh` | storage within 0.8% in 9 models (RainGarden 2%); flows within 2.5% in 9 (RainGarden 8%); heads see below |
| Save to `.GIFM`, reopen unchanged | `tests/roundtrip.sh` | all 10 identical |
| Export, run in stock OpenHydroQual | `tests/export.sh` | same results as the app for all 10 |
| Three experiments, saved and run by legacy GIFMod | `tests/experiments.sh` | each within 0.9%; re-save and removing an experiment work |
| Water quality (4 cases) | `tests/wq/` | within 3.6% |
| FAO-56 and transpiration ET | `tests/wq/et_*` | storage within 1.2% |
| Calibration across two experiments (GA) | `tests/calibration/run.sh` | Ks 0.233 for a true 0.250 |

Known differences from legacy GIFMod:

- Very dry soil layers (RainGarden's substrate) have heads far from legacy
  GIFMod's, with any evapotranspiration model. Storage and flows agree.
- Some heads in InfiltrationTrench and BioswaleWithoutPipe differ by up to
  about 11%, and ShallowPermeablePavement gravel heads are sensitive to the
  solver's step size.
- Deep soil flows on edited soil columns differ by about 6%.
- GIFMod fits one standard deviation per observation group between e^-4 and
  e^4. That range is too coarse for small observed values such as storage in
  m³, so fit heads or scale such observations.
- The OHQ expression `_ups(a+b;c)` with a compound first argument evaluates
  wrongly, so GIFMod's types write upwinding with `_hsd`.
