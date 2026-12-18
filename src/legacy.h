// Legacy GIFMod model files (.GIFM).
//
// Reading: the QDataStream file is decoded (as tools/gfm2json did) and turned
// into an OpenHydroQual script that uses gifmod_components.json. Connector
// values are written as stored; what GIFMod derives at run time (connector
// parameters inherited from blocks, flow direction, lookup tables, user
// expressions) is done by gifmodui::PrepareForRun when the model runs, so the
// imported model stays editable. C++ port of tools/gifmod2ohq/gfm2ohq.py.
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace legacy {

// .GIFM -> {"header": ..., "items": [...]} (same layout as gfm2json).
QJsonObject ReadGifm(const QString &path, QString *error);

struct ImportResult {
    QString script;          // OHQ script text
    QStringList warnings;
    QStringList experiments;
    QString experiment;      // the one imported
};

// model: output of ReadGifm. modelDir: folder of the .GIFM (relative file
// names). outDir: where converted time series are written. resourceDir:
// folder with main_components.json, gifmod_components.json and
// GIFModGUIPropList.csv.
bool ToScript(const QJsonObject &model, const QString &modelDir, const QString &outDir,
              const QString &resourceDir, const QString &experiment, ImportResult *out,
              QString *error);

}
