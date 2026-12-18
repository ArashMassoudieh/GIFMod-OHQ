// Read before every source file (forced include, see GIFMod.pro) so that
// OpenHydroQual's mainwindow.h uses GIFMod's resource folder: "resources"
// next to the executable, holding OpenHydroQual's resources plus GIFMod's
// component plugin and icons.
#pragma once
#if defined(__cplusplus) && __has_include(<QCoreApplication>)
#include <QCoreApplication>
#include <string>
#define RESOURCE_DIRECTORY (QCoreApplication::applicationDirPath().toStdString() + "/resources")
#endif
