# Calibration across experiments

`run.sh` builds a two-experiment soil column (wetter top layers in
experiment 1 than in 2), makes "observed" heads at Soil Column (3) for each
experiment from a legacy GIFMod run with the wizard's Ks (0.2496 m/day), then
turns the soil Ks into a GIFMod parameter (starting value 0.08, range
0.02-2) and calibrates it with the genetic algorithm on both experiments
together.

Result (2026-12-19, 16 x 10 GA): Ks = 0.254. Saved back to .GIFM, legacy
GIFMod opens the file and runs it with the calibrated value; heads match the
app's run per experiment.

GIFMod estimates one error standard deviation per observation group as a
log-normal parameter with range e^-4 to e^4 (as legacy GIFMod does). With
storage observations in m^3 (values near 0.02) that lower bound is too large
to identify Ks, in legacy GIFMod too; heads work.
