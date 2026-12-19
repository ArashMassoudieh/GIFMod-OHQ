// Legacy GIFMod model files (.GIFM).
//
// Reading: the QDataStream file is decoded (as tools/gfm2json did) and turned
// into an OpenHydroQual script that uses gifmod_components.json. Connector
// values are written as stored; what GIFMod derives at run time (connector
// parameters inherited from blocks, flow direction, lookup tables, user
// expressions) is done by gifmodui::PrepareForRun when the model runs, so the
// imported model stays editable. C++ port of tools/gifmod2ohq/gfm2ohq.py.
#pragma once
#include <QMap>

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <map>
#include <QStringList>

class System;

namespace legacy {

// .GIFM -> {"header": ..., "items": [...]} (same layout as gfm2json).
QJsonObject ReadGifm(const QString &path, QString *error);

struct ImportResult {
    QString script;          // OHQ script text
    QStringList warnings;
    QStringList experiments;
    QString experiment;      // the one imported
    // Water quality, for writing back: GIFMod entity name -> OHQ object name,
    // and OHQ constituent (compartment) -> its initial-condition key:
    // "C|constituent|solid|phase label" or "P|particle|phase label".
    std::map<QString, QString> wqObjects;
    std::map<QString, QString> wqCompartments;
};

// model: output of ReadGifm. modelDir: folder of the .GIFM (relative file
// names). outDir: where converted time series are written. resourceDir:
// folder with main_components.json, gifmod_components.json and
// GIFModGUIPropList.csv.
bool ToScript(const QJsonObject &model, const QString &modelDir, const QString &outDir,
              const QString &resourceDir, const QString &experiment, ImportResult *out,
              QString *error);

// Writes the model in sys back to a legacy .GIFM file. Objects, values and
// experiments that the OHQ model does not hold are kept from `original` (the
// .GIFM it was imported from, or GIFMod's empty-model template in
// resourceDir when empty). Values are written only where they differ from
// what the original gives, for `experiment` (and for all experiments when the
// model has only one). Returns false with *error set.
bool WriteGifm(System *sys, const QString &path, const QString &original,
               const QString &resourceDir, const QString &experiment,
               QStringList *warnings, QString *error);

// Copies the .GIFM `source` to `path` with the experiment list replaced by
// `experiments`: experiments not in the list lose their values, new ones get a
// copy of the values of copyFrom[new] (default: the source's first experiment).
// Applies edits to the raw items of a .GIFM (for building test models):
// ops is a list of {"find": {key: value...}} or {"new": {item}}, each with
// optional "set" (raw item keys), "props" (GIFMod property codes, written for
// all experiments) and "delete": true.
bool PatchGifm(const QString &in, const QJsonArray &ops, const QString &out, const QString &resourceDir,
               QString *error);

bool RestructureExperiments(const QString &source, const QString &path, const QStringList &experiments,
                            const QMap<QString, QString> &copyFrom, QString *error);

}
