#!/bin/bash
# Builds legacy GIFMod (Qt5) with the missing-return patch, then the headless driver.
# Usage: build.sh <path-to-GIFMod-checkout>   (Ubuntu 24.04: qtbase5-dev liblapack-dev libblas-dev libarmadillo-dev)
set -e
SRC=$(realpath "$1"); HERE=$(dirname $(realpath "$0"))
git -C "$SRC" apply "$HERE/gifmod-missing-returns.patch" || echo "patch already applied?"
mkdir -p build-legacy && cd build-legacy
/usr/lib/qt5/bin/qmake "$SRC/GIFMod.pro" CONFIG+=release && make -j$(nproc)
B="$SRC/builds/release"
Q=/usr/include/x86_64-linux-gnu/qt5
g++ -c -fPIC -std=c++14 -fopenmp -DGIFMOD -DQT_version -DUNICODE -DARMA_USE_LAPACK -DARMA_USE_BLAS -DQT_NO_DEBUG \
  -I"$SRC/include" -I"$SRC/src/GUI" -I"$SRC/src/GUI/Wizard" -I"$SRC/src/duktape" -I"$SRC/src/dukglue" -I"$SRC/src/core" -I"$SRC/src/scripting" -I"$B/tmp-UI" \
  -I$Q -I$Q/QtWidgets -I$Q/QtGui -I$Q/QtCore -I$Q/QtPrintSupport "$HERE/headless_main.cpp" -o headless_main.o
g++ -fopenmp -o "$B/gifmod_headless" headless_main.o $(ls $B/obj/*.o | grep -v '/main.o$') -llapack -lblas -lgomp -lQt5PrintSupport -lQt5Widgets -lQt5Gui -lQt5Core -lGL -lpthread
cp "$SRC/bindata/formulas.txt" "$SRC/bindata/GIFModGUIPropList.csv" "$B/"
echo "built $B/gifmod_headless"
