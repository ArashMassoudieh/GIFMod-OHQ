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
| et_fao | FAO-56 evapotranspiration with a crop-coefficient series (RainGarden) | storage 1%, worst series 6.9% |
| et_moist | transpiration based on moisture content (RainGarden) | storage 1%, worst series 9.1% (substrate head) |

Saving back: a model edited in the app (initial concentrations, particle and
flux parameters, reactions switch, connector settling) and saved to .GIFM runs
in legacy GIFMod within 1.9% of the app.

In a patch, `@CASE@` stands for the case folder (legacy GIFMod needs absolute
paths for data files). The ET cases share RainGarden's dry-substrate heads,
which differ from legacy GIFMod by far more with the stock Penman model too,
so look at storage and flows there.
