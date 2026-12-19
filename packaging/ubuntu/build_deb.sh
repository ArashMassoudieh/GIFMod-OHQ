#!/bin/bash
# Build GIFMod and package it as an Ubuntu .deb, the same way OpenHydroQual's
# build_OHQ_and_push.sh does: fixed file name gifmod_amd64.deb, uploaded to a
# GitHub release tagged v$VERSION.
#
#   packaging/ubuntu/build_deb.sh 2.0.0            # build the .deb only
#   packaging/ubuntu/build_deb.sh 2.0.0 --upload   # also upload it with gh
#
# Needs: qmake6, make, g++, dpkg-dev, Qt 6 (Charts, SVG), Armadillo, GSL,
# OpenBLAS (see README "Build (Linux)"); gh for --upload.
# The .deb installs to /opt/GIFMod with resources/ next to the executable
# (src/gifmod_paths.h), a /usr/bin/gifmod link and a desktop entry.

set -e

# === Settings ===
VERSION="${1:-2.0.0}"
UPLOAD=0
[ "$2" = "--upload" ] && UPLOAD=1
PACKAGE_NAME="gifmod"
ARCH="amd64"
VERSIONED_DEB_FILE="${PACKAGE_NAME}_${VERSION}_${ARCH}.deb"
FIXED_NAME="gifmod_amd64.deb"
RELEASE_TAG="v$VERSION"
GITHUB_REPO="${GITHUB_REPO:-ArashMassoudieh/GIFMod-OHQ}"

REPO_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
PKG_DIR="$REPO_DIR/packaging/ubuntu"
BUILD_DIR="$REPO_DIR/build-deb"
STAGING_DIR="$BUILD_DIR/GIFMod-deb"
APP_DIR="$STAGING_DIR/opt/GIFMod"
OUT_DIR="${OUT_DIR:-$REPO_DIR}"

if [ ! -f "$REPO_DIR/external/OpenHydroQual/OpenHydroQual.pro" ] || \
   [ ! -f "$REPO_DIR/external/OpenHydroQual/jsoncpp/src/lib_json/json_value.cpp" ]; then
    echo "🔄 Fetching submodules..."
    git -C "$REPO_DIR" submodule update --init --recursive
fi

# === Step 1: Build the Qt application ===
# CONFIG+=portable drops -march=native so the package runs on any x86-64 CPU.
echo "🔧 Running qmake6..."
mkdir -p "$BUILD_DIR"
( cd "$BUILD_DIR" && qmake6 "$REPO_DIR/GIFMod.pro" CONFIG+=release CONFIG+=portable )

echo "⚙️ Running make..."
nice make -C "$BUILD_DIR" -j"$(nproc)"

# === Step 2: Prepare staging directory ===
echo "🧹 Preparing staging directory..."
rm -rf "$STAGING_DIR"
mkdir -p "$APP_DIR" "$STAGING_DIR/DEBIAN" "$STAGING_DIR/usr/bin" \
         "$STAGING_DIR/usr/share/applications" "$STAGING_DIR/usr/share/pixmaps"

echo "📦 Copying binary and resources..."
install -m 755 -s "$BUILD_DIR/GIFMod" "$APP_DIR/GIFMod"
# Same merge as the build's copyres step: OHQ's resources, then GIFMod's.
mkdir -p "$APP_DIR/resources"
cp -r "$REPO_DIR/external/OpenHydroQual/resources/." "$APP_DIR/resources/"
cp -r "$REPO_DIR/resources/." "$APP_DIR/resources/"
# Drop editor and backup leftovers that live in the resources folders.
find "$APP_DIR/resources" \( -name '*.bak*' -o -name '.Rhistory' -o -name '*~' \) -delete
find "$APP_DIR" -type d -exec chmod 755 {} +
find "$APP_DIR/resources" -type f -exec chmod 644 {} +

ln -s /opt/GIFMod/GIFMod "$STAGING_DIR/usr/bin/gifmod"
install -m 644 "$PKG_DIR/gifmod.desktop" "$STAGING_DIR/usr/share/applications/gifmod.desktop"
install -m 644 "$REPO_DIR/resources/Icons/GIFMod_template.png" "$STAGING_DIR/usr/share/pixmaps/gifmod.png"

# === Step 2b: Write DEBIAN/control with version and library dependencies ===
echo "📝 Writing DEBIAN/control..."
SHLIB_TMP="$(mktemp -d)"
mkdir -p "$SHLIB_TMP/debian"
printf 'Source: gifmod\n\nPackage: gifmod\nArchitecture: any\n' > "$SHLIB_TMP/debian/control"
DEPENDS="$( cd "$SHLIB_TMP" && dpkg-shlibdeps -O "$APP_DIR/GIFMod" 2>/dev/null | sed -n 's/^shlibs:Depends=//p' )"
rm -rf "$SHLIB_TMP"
if [ -z "$DEPENDS" ]; then
    echo "⚠️ dpkg-shlibdeps gave nothing; using OpenHydroQual's list."
    DEPENDS="libqt6core6, libqt6gui6, libqt6widgets6, libqt6charts6, libqt6svg6, libqt6svgwidgets6, libqt6printsupport6, libqt6opengl6, libqt6openglwidgets6, libqt6concurrent6, libgsl27, libgslcblas0, libopenblas0, libarmadillo12, libsuperlu6, libgomp1, libgfortran5, libstdc++6"
fi
INSTALLED_SIZE="$(du -sk "$STAGING_DIR/opt" | cut -f1)"
sed -e "s/@VERSION@/$VERSION/" -e "s/@DEPENDS@/$DEPENDS/" "$PKG_DIR/control.in" > "$STAGING_DIR/DEBIAN/control"
echo "Installed-Size: $INSTALLED_SIZE" >> "$STAGING_DIR/DEBIAN/control"

# === Step 3: Build .deb package ===
echo "📦 Building .deb package..."
dpkg-deb --root-owner-group --build "$STAGING_DIR" "$OUT_DIR/$VERSIONED_DEB_FILE"

# === Step 4: Rename to fixed name for latest GitHub download compatibility ===
mv -f "$OUT_DIR/$VERSIONED_DEB_FILE" "$OUT_DIR/$FIXED_NAME"
echo "✅ Built $OUT_DIR/$FIXED_NAME (version $VERSION)"

[ "$UPLOAD" = 1 ] || { echo "ℹ️ Not uploaded. Re-run with --upload to publish."; exit 0; }

# === Step 5: Upload to GitHub release ===
echo "🚀 Uploading to GitHub release: $RELEASE_TAG..."
if ! gh release view "$RELEASE_TAG" --repo "$GITHUB_REPO" > /dev/null 2>&1; then
    echo "📢 Creating new release $RELEASE_TAG..."
    gh release create "$RELEASE_TAG" "$OUT_DIR/$FIXED_NAME" \
        --repo "$GITHUB_REPO" \
        --title "GIFMod $VERSION" \
        --notes "Release of GIFMod version $VERSION (Ubuntu package: sudo apt install ./$FIXED_NAME)"
else
    echo "📤 Uploading .deb to existing release..."
    gh release upload "$RELEASE_TAG" "$OUT_DIR/$FIXED_NAME" \
        --repo "$GITHUB_REPO" \
        --clobber
fi

echo "🎉 Success: $FIXED_NAME uploaded to GitHub release $RELEASE_TAG!"
