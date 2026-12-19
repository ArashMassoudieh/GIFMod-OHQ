# GIFMod on the OpenHydroQual engine

GIFMod's look and component set (Soil, Pond, Storage, Catchment, Darcy and
Stream blocks, one connector tool, evapotranspiration models, experiments)
running on the OpenHydroQual (OHQ) engine. Models can be exchanged with
OpenHydroQual.

## Layout

| Path | What |
|---|---|
| `external/OpenHydroQual` | OHQ as a git submodule (GUI and engine sources) |
| `resources/gifmod_components.json` | GIFMod's governing equations as an ordinary OHQ plugin. This file is the source of truth: edit it by hand like any OHQ template. |
| `resources/Icons/` | GIFMod icons |
| `src/` | App entry point and GIFMod rules (connector type choice, connector defaults inherited from blocks) |
| `tools/gifmod2ohq/` | Python converter from legacy GIFMod models to OHQ scripts, and the generator that bootstrapped `gifmod_components.json` from GIFMod's `formulas.txt`. The JSON has since been edited by hand (GIFMod labels, for example), so do not regenerate it over those edits. |
| `tools/ohq_run/` | Command-line runner used by the regression tests |

## Build (Linux)

```
git submodule update --init --recursive
mkdir build && cd build
qmake6 ../GIFMod.pro CONFIG+=release && make -j
./GIFMod model.ohq
```

Needs Qt 6, Armadillo, GSL and OpenBLAS, the same as OpenHydroQual. The build
copies OHQ's resources and GIFMod's into `build/resources`.

The app needs a few generic hooks in OpenHydroQual (block icon gradients, an
overridable resource folder, and `#ifdef GIFMOD_APP` hooks in the main window
and diagram view). They are on the `gifmod-hooks` branch of the submodule and
are meant to go upstream into OpenHydroQual.

## Status

- Converter: all 10 GIFMod wizard models convert and run. By default the
  converter reproduces GIFMod's smoothed retention-curve tables; `--exact` uses
  the exact van Genuchten formulas instead.
- App: opens converted models with GIFMod-style blocks and toolbars. A connector
  drawn between two blocks gets its flow law from the block types and their
  elevations. Connector parameters, area and length left at 0 are filled from
  the blocks at run time, as GIFMod does.
- Opens and saves legacy `.GIFM` files directly (File > Open, Save, Save As).
- File > Export to OpenHydroQual writes a plain `.ohq` model that stock
  OpenHydroQual opens and runs with the same results as the app. Next to it go
  `gifmod_components.json` (GIFMod's equations as an OHQ plugin) and, when the
  model needs them, `<name>_gifmod_types.json` (per-model types holding GIFMod's
  lookup tables and user expressions). Keep these files together when you move
  the model. From the command line: `GIFMod model.GIFM --export-ohq model.ohq`.
- Project Explorer and toolbar arranged like GIFMod's. PID controllers are not
  carried over.
- Experiments, as in GIFMod: the toolbar combo box picks "All experiments" or
  one experiment; New / Copy from current / Remove current are on the toolbar
  and the Experiments menu. A value changed under "All experiments" goes to
  every experiment. Run runs the experiment shown. Saving writes every
  experiment to the .GIFM; export writes one .ohq per experiment.
- Next: water quality, calibration across experiments.

The test scripts in `tools/gifmod2ohq` still use the absolute paths of the
development machine. They need a small config step before others can run them.
