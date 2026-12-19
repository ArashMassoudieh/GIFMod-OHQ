# GIFMod on the OpenHydroQual engine.
#
# Builds OpenHydroQual's GUI and engine sources (git submodule in
# external/OpenHydroQual) with GIFMod's entry point, component plugin and
# branding. Build out of tree:  mkdir build && cd build && qmake6 ../GIFMod.pro && make

OHQ = $$PWD/external/OpenHydroQual
include($$OHQ/OpenHydroQual.pro)

# qmake resolves file names in an included .pro against this file's folder,
# so point OpenHydroQual's relative entries at the submodule.
for(var, $$list(SOURCES HEADERS FORMS RESOURCES INCLUDEPATH DISTFILES)) {
    fixed =
    for(f, $$var) {
        contains(f, "^(/|\\$|[A-Za-z]:).*") {
            fixed += $$f
        } else {
            fixed += $$OHQ/$$f
        }
    }
    $$var = $$fixed
}

SOURCES -= $$OHQ/main.cpp
SOURCES += src/gifmod_main.cpp src/calibration.cpp src/experiments.cpp src/gifmodui.cpp src/gexpr.cpp src/legacy.cpp src/gifmodtree.cpp
HEADERS += src/calibration.h src/experiments.h src/gifmodui.h src/gifmod_paths.h src/gexpr.h src/legacy.h src/gifmodtree.h
INCLUDEPATH += $$PWD/src $$OHQ

TARGET = GIFMod
DEFINES += GIFMOD_APP

# For packages that run on other machines (packaging/ubuntu/build_deb.sh
# passes CONFIG+=portable): OpenHydroQual's .pro tunes for the build machine's
# CPU, which can crash with "illegal instruction" on older CPUs.
portable: QMAKE_CXXFLAGS -= -march=native

# GIFMod keeps its resources next to the executable (see src/gifmod_paths.h),
# merged from OpenHydroQual's resources and GIFMod's own.
gcc|clang: QMAKE_CXXFLAGS += -include $$PWD/src/gifmod_paths.h
msvc: QMAKE_CXXFLAGS += /FI$$shell_path($$PWD/src/gifmod_paths.h)
!macx {
    copyres.commands = $(MKDIR) $$shell_path($$OUT_PWD/resources) && \
        $(COPY_DIR) $$shell_path($$OHQ/resources/.) $$shell_path($$OUT_PWD/resources) && \
        $(COPY_DIR) $$shell_path($$PWD/resources/.) $$shell_path($$OUT_PWD/resources)
    QMAKE_EXTRA_TARGETS += copyres
    POST_TARGETDEPS += copyres
}
