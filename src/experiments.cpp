#include "experiments.h"

#include "legacy.h"
#include "System.h"
#include "Script.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

namespace gifmodui {

namespace {

bool IsInitialConcentration(const std::string &q)
{
    static const std::string suffix = ":concentration";
    return q.size() > suffix.size() && q.compare(q.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool Wanted(Object *o, const std::string &q)
{
    if (q == "name" || q == "x" || q == "y" || q == "_width" || q == "_height") return false;
    Quan *v = o->Variable(q);
    if (!v) return false;
    // A constituent's initial concentration is an expression quantity that
    // holds a value; it differs between experiments too.
    if (IsInitialConcentration(q)) return true;
    return v->AskFromUser() && v->GetType() != Quan::_type::expression;
}

std::string Value(Object *o, const std::string &q)
{
    return o->Variable(q)->GetProperty(IsInitialConcentration(q));
}

void Take(Object *o, std::map<std::string, std::string> &out)
{
    for (auto &kv : *o->GetVars())
        if (Wanted(o, kv.first))
            out[kv.first] = Value(o, kv.first);
}

void Put(Object *o, const std::map<std::string, std::string> &in)
{
    for (const auto &kv : in)
        if (o->HasQuantity(kv.first) && Wanted(o, kv.first)
            && Value(o, kv.first) != kv.second)
            o->SetProperty(kv.first, kv.second, true, false);
}

} // namespace

Snapshot TakeSnapshot(System *sys)
{
    Snapshot s;
    for (unsigned i = 0; i < sys->BlockCount(); i++) Take(sys->block(i), s[sys->block(i)->GetName()]);
    for (unsigned i = 0; i < sys->LinksCount(); i++) Take(sys->link(i), s[sys->link(i)->GetName()]);
    for (unsigned i = 0; i < sys->SourcesCount(); i++) Take(sys->source(i), s[sys->source(i)->GetName()]);
    auto &st = s[SettingsKey()];
    for (unsigned k = 0; k < sys->SettingsCount(); k++)
        for (auto &kv : *sys->Setting(k)->GetVars())
            st[kv.first] = sys->Setting(k)->Variable(kv.first)->GetProperty();
    return s;
}

void ApplySnapshot(System *sys, const Snapshot &s)
{
    for (const auto &[name, vals] : s)
    {
        if (name == SettingsKey())
        {
            for (unsigned k = 0; k < sys->SettingsCount(); k++)
                for (auto &kv : *sys->Setting(k)->GetVars())
                {
                    auto it = vals.find(kv.first);
                    if (it != vals.end() && sys->Setting(k)->Variable(kv.first)->GetProperty() != it->second)
                        sys->SetSystemSettingsObjectProperties(kv.first, it->second, false);
                }
            continue;
        }
        if (Object *o = sys->object(name)) Put(o, vals);
    }
}

Experiments &Experiments::instance()
{
    static Experiments e;
    return e;
}

void Experiments::Reset()
{
    names = sourceNames = QStringList{"experiment1"};
    current = names.first();
    values.clear();
    allBase.clear();
    copyFrom.clear();
    changed();
}

bool Experiments::Load(const QString &gifm, const QString &resourceDir, System *sys, QString *error,
                       const QString &loaded)
{
    const QJsonObject model = legacy::ReadGifm(gifm, error);
    if (model.isEmpty()) return false;
    const QFileInfo fi(gifm);
    QDir dir(fi.absolutePath());
    const QString files = dir.absoluteFilePath(fi.completeBaseName() + "_files");
    QDir().mkpath(files);

    legacy::ImportResult first;
    if (!legacy::ToScript(model, fi.absolutePath(), files, resourceDir, QString(), &first, error))
        return false;
    names = sourceNames = first.experiments;
    current = names.contains(loaded) ? loaded : names.first();
    values.clear();
    allBase.clear();
    copyFrom.clear();
    values[current] = TakeSnapshot(sys);

    QDir tmp(QDir::temp().absoluteFilePath("gifmod-import"));
    tmp.mkpath(".");
    for (int i = 0; i < names.size(); i++)
    {
        if (names[i] == current) continue;
        legacy::ImportResult r;
        if (!legacy::ToScript(model, fi.absolutePath(), files, resourceDir, names[i], &r, error))
            return false;
        const QString script = tmp.absoluteFilePath(fi.completeBaseName() + "." + QString::number(i) + ".ohq");
        QFile f(script);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            if (error) *error = QObject::tr("cannot write %1").arg(script);
            return false;
        }
        QTextStream(&f) << r.script;
        f.close();
        System other;
        other.SetDefaultTemplatePath((resourceDir + "/").toStdString());
        other.SetWorkingFolder((fi.absolutePath() + "/").toStdString());
        other.SetSilent(true);
        Script scr(script.toStdString(), &other);
        other.CreateFromScript(scr, (resourceDir + "/settings.json").toStdString());
        values[names[i]] = TakeSnapshot(&other);
    }
    changed();
    return true;
}

void Experiments::Capture(System *sys)
{
    const Snapshot now = TakeSnapshot(sys);
    if (!IsAll())
    {
        values[current] = now;
        return;
    }
    // A value changed under "All experiments" goes to every experiment.
    for (const auto &[obj, vals] : now)
    {
        auto base = allBase.find(obj);
        for (const auto &[q, v] : vals)
        {
            const bool same = base != allBase.end() && base->second.count(q) && base->second.at(q) == v;
            if (same) continue;
            for (const QString &e : names) values[e][obj][q] = v;
        }
    }
    allBase = now;
}

const Snapshot *Experiments::Values(const QString &name) const
{
    auto it = values.find(name);
    return it == values.end() ? nullptr : &it->second;
}

bool Experiments::Select(System *sys, const QString &name)
{
    if (name != AllExperiments() && !names.contains(name)) return false;
    if (name == current) return true;
    Capture(sys);
    current = name;
    const QString shown = IsAll() ? names.first() : name;
    if (values.count(shown)) ApplySnapshot(sys, values[shown]);
    if (IsAll()) allBase = TakeSnapshot(sys);
    changed();
    return true;
}

QString Experiments::Add(System *sys, const QString &from)
{
    Capture(sys);
    int n = names.size() + 1;
    QString name;
    do name = QString("experiment%1").arg(n++); while (names.contains(name));
    const QString src = names.contains(from) ? from : names.first();
    values[name] = values.count(src) ? values[src] : TakeSnapshot(sys);
    names << name;
    copyFrom[name] = copyFrom.value(src, src);   // a new one copied from a new one copies its source
    current = name;
    ApplySnapshot(sys, values[name]);
    changed();
    return name;
}

bool Experiments::Remove(System *sys, const QString &name)
{
    if (names.size() < 2 || !names.contains(name)) return false;
    Capture(sys);
    names.removeAll(name);
    values.erase(name);
    copyFrom.remove(name);
    current = names.first();
    ApplySnapshot(sys, values[current]);
    changed();
    return true;
}

void Experiments::MarkSaved()
{
    sourceNames = names;
    copyFrom.clear();
}

}
