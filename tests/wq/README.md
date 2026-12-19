# Water-quality checks against legacy GIFMod

Each folder holds `patch.json` (edits applied to a wizard model, named in
`base`) that switches on a water-quality feature. `run_case.sh <folder>`
builds the model, runs legacy GIFMod and the OHQ engine, and scores them
(`compare_wq.txt`, `compare_hydro.txt`: NRMSE per series).

| case | what it covers | worst NRMSE (2026-12-19) |
|---|---|---|
| pond_rxn | reactions (DO, DOC, NH3, NOx) in a pond | 1.9% |
| soil_sorb | soil sorption, exchange | 1.6% |
| stream_tss | triple-phase particles, settling, particle-bound DO, constant-rate flux, linear sorbed build-up | 2.6% |
| stream_dual | dual-phase particles, free-surface flux, exponential build-up | 2.5% |

Saving back: a model edited in the app (initial concentrations, particle and
flux parameters, reactions switch, connector settling) and saved to .GIFM runs
in legacy GIFMod within 1.9% of the app.
