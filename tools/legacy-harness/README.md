# Legacy GIFMod headless driver

Runs the old GIFMod engine without its GUI, to make reference results that
the tests compare with. It builds a model from a wizard template and a
parameter file, or loads a `.GIFM`, runs it offscreen and leaves GIFMod's
output files (`hydro_output_experiment1.txt`, ...) in the output folder.

Build on Ubuntu 24.04 (Qt 5):

```
sudo apt install qtbase5-dev liblapack-dev libblas-dev libarmadillo-dev
git clone https://github.com/ArashMassoudieh/GIFMod.git ../GIFMod
tools/legacy-harness/build.sh ../GIFMod      # -> ../GIFMod/builds/release/gifmod_headless
```

`gifmod-missing-returns.patch`, applied by `build.sh`: GIFMod has 20
non-void functions that can fall off the end. With a current GCC that is
undefined behaviour and crashed the wizard reader. The patch adds fallback
returns only; it changes no physics.

Usage:

```
gifmod_headless --wiz T.wiz --params params.txt --out dir [--norun] [--novalidate]
gifmod_headless --model file.GIFM --out dir
```

The params file has one `name=value[unit]` per line. Run the driver from its
own folder (it reads `formulas.txt` and `GIFModGUIPropList.csv` there);
`tests/env.sh`'s `legacy_run` does that.

`make_golden.sh` runs every shipped wizard with the parameters in
`tests/golden/<case>/params.txt` into `build/golden`. Two shipped wizards have
validation criteria that always fail (RainGarden's `Solar_ceoff` typo,
BioswaleWithPipe's `less=0.`), so it passes `--novalidate`. The soil column
wizard's dates do not apply, so that case runs from day 0 to 1; the others
run September 2010.
