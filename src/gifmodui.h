// GIFMod front end on the OpenHydroQual engine.
//
// GIFMod has one "connector" tool: the flow law is chosen from the types of
// the two blocks it joins (formulas.txt), from which one sits higher, and from
// whether the interface area is fixed. gifmod_components.json carries one OHQ
// link type per case (GIFMod_<Src>_<Dst>[_up][_va]); the helpers here pick the
// right one and fill in the values that GIFMod inherits from the blocks when a
// connector leaves them at 0 (Medium.cpp, CMedium::set_default_params).
#pragma once

#include <QString>
#include <QStringList>
#include <string>

class System;
class Link;

class AboutDialog;
class QString;

namespace gifmodui {

// Fills OpenHydroQual's About dialog with GIFMod's name, version and credits.
void ConfigureAbout(AboutDialog *dialog, const QString &engineVersion);


// Name of the single connector action on the Links toolbar.
inline const char *ConnectorTool() { return "GIFMod_connector"; }

// Template file loaded on top of main_components.json.
inline const char *ComponentsFile() { return "gifmod_components.json"; }

// "GIFMod_Soil_table_2" -> "Soil"; "" when the type is not a GIFMod block.
QString BaseBlockType(const std::string &ohqType);

// True for the types the app offers on its toolbars.
bool IsGIFModBlockType(const std::string &ohqType);
bool IsGIFModSourceType(const std::string &ohqType);

// Pair link type for a connector from src to dst, or "" with *why set.
QString ResolveConnectorType(System *sys, const std::string &src, const std::string &dst,
                             bool constantArea, QString *why);

// Imports a legacy .GIFM file: writes an OHQ script into a temporary folder
// and converted time series into "<name>_files" next to the .GIFM. Returns
// the script's path, or "" with *error set.
QString ImportLegacy(const QString &gifm, const QString &resourceDir, QStringList *notes,
                     QString *error, const QString &experiment = QString());

// The .GIFM the current model came from and the experiment it was imported
// for. Saving to .GIFM keeps what OHQ does not hold from that file.
void SetLegacySource(const QString &gifm, const QString &experiment);
QString LegacySource();

// Writes sys as a legacy .GIFM (legacy::WriteGifm) and makes it the source.
bool SaveLegacy(System *sys, const QString &path, const QString &resourceDir,
                QStringList *notes, QString *error);

// Run-time pass on the copy of the system that is about to be solved:
// re-picks the pair type (z0 may have changed since the connector was drawn)
// and fills parameters, area and length that are 0 from the blocks, as GIFMod
// does when it builds its model. Returns notes for the log.
QStringList PrepareForRun(System *sys);

// Write the model as a plain OpenHydroQual .ohq script (prepared as for a run),
// with gifmod_components.json and any model-specific types next to it.
bool ExportOhq(System *sys, const QString &path, const QString &resourceDir,
               QStringList *notes, QString *error);
// The same for every experiment: one file, or <name>_<experiment>.ohq each
// when the model has several. *written lists the .ohq files.
bool ExportOhqExperiments(System *sys, const QString &path, const QString &resourceDir,
                          QStringList *notes, QString *error, QStringList *written);

}
