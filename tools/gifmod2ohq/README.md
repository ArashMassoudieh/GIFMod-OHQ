# Python converter (first prototype)

The first converter from GIFMod models to OpenHydroQual scripts, and the
generator that bootstrapped `resources/gifmod_components.json` from GIFMod's
`formulas.txt`. The app's C++ reader (`src/legacy.cpp`) has replaced the
converter, and `gifmod_components.json` has been edited by hand since, so do
not regenerate it over those edits.

Still in use:

- `compare.py`, `compare_wq.py`: score OHQ output against legacy GIFMod
  output (used by `tests/`).
- `add_wq_types.py`: adds the water-quality, evapotranspiration and
  observation types to `gifmod_components.json`. It is idempotent; run it
  after changing those types in the script.
- `gexpr.py`: reference for GIFMod's expression syntax; `tests/gexpr` checks
  the C++ port against it.

The converter itself (`gfm2ohq.py`, `run_all.sh`, `test_runpass.sh`) reads
`model.json` files that `tools/gfm2json` writes from a `.GIFM`, and needs
`GIFMOD_SRC` (a GIFMod checkout, for `formulas.txt`).
