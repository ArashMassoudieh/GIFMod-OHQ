// GIFMod experiments on the OpenHydroQual engine.
//
// A GIFMod model has one network (blocks and connectors) and one or more
// "experiments": the same network with its own property values, forcing and
// observations. OpenHydroQual has no such notion, so the app keeps one OHQ
// System for editing and running, and this store keeps the values of every
// experiment. Selecting an experiment stores the values on screen for the one
// that was shown and puts the selected one's values on the System.
//
// "All experiments" works as in GIFMod: it shows the first experiment's values,
// and a value changed while it is selected is given to every experiment.
#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <functional>
#include <map>
#include <string>

class System;

namespace gifmodui {

inline const char *AllExperiments() { return "All experiments"; }

// object name -> quantity -> value, for the values a user can set. Settings
// are under SettingsKey().
using Snapshot = std::map<std::string, std::map<std::string, std::string>>;
inline const char *SettingsKey() { return "__settings__"; }
Snapshot TakeSnapshot(System *sys);
void ApplySnapshot(System *sys, const Snapshot &s);

class Experiments
{
public:
    static Experiments &instance();

    // A model with one experiment ("experiment1"), as GIFMod starts.
    void Reset();
    // Reads every experiment of a .GIFM. sys already holds `loaded` (default:
    // the first experiment), which becomes the current one.
    bool Load(const QString &gifm, const QString &resourceDir, System *sys, QString *error,
              const QString &loaded = QString());

    QStringList Names() const { return names; }
    QString Current() const { return current; }
    bool IsAll() const { return current == AllExperiments(); }

    // Keeps what is on screen for the experiment shown, then shows `name`.
    bool Select(System *sys, const QString &name);
    // New experiment (a copy of copyFrom, or of the first experiment), selected.
    QString Add(System *sys, const QString &copyFrom = QString());
    // Removes an experiment (not the last one) and shows the first.
    bool Remove(System *sys, const QString &name);
    // Stores the values on screen for the experiment shown.
    void Capture(System *sys);
    // A copy of the values of one experiment, after Capture.
    const Snapshot *Values(const QString &name) const;

    // Experiments not in the file the model came from -> experiment they copy.
    QMap<QString, QString> NewExperiments() const { return copyFrom; }
    QStringList SourceNames() const { return sourceNames; }
    void MarkSaved();

    // Called when the list or the current experiment changes (GUI combo box).
    std::function<void()> onChanged;

private:
    void changed() { if (onChanged) onChanged(); }
    QStringList names, sourceNames;
    QString current;
    std::map<QString, Snapshot> values;
    Snapshot allBase;              // what "All experiments" showed when selected
    QMap<QString, QString> copyFrom;
};

}
