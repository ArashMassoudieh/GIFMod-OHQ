#include "legacy.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QTextStream>
#include <QVariant>
#include <cmath>
#include <map>
#include <set>

namespace legacy {

// ---------------------------------------------------------------------------
// .GIFM reader

namespace {

QJsonValue ToJson(const QVariant &v)
{
    switch (v.typeId()) {
    case QMetaType::QVariantMap: {
        QJsonObject o;
        const QVariantMap m = v.toMap();
        for (auto it = m.begin(); it != m.end(); ++it) o.insert(it.key(), ToJson(it.value()));
        return o;
    }
    case QMetaType::QVariantList: {
        QJsonArray a;
        for (const QVariant &x : v.toList()) a.append(ToJson(x));
        return a;
    }
    case QMetaType::QStringList: return QJsonArray::fromStringList(v.toStringList());
    case QMetaType::Bool: return v.toBool();
    case QMetaType::Int: case QMetaType::UInt: case QMetaType::LongLong: case QMetaType::ULongLong:
        return v.toLongLong();
    case QMetaType::Double: case QMetaType::Float: return v.toDouble();
    case QMetaType::QString: return v.toString();
    default:
        return v.canConvert<QString>() ? QJsonValue(v.toString()) : QJsonValue();
    }
}

// PropList::compact(): "experiment$$$property$$$value###..." where value may be
// XString::compact() "%compacted%value;unit;unitsList...;defaultUnit;".
QJsonObject DecodeProperties(const QString &c)
{
    QJsonObject byExperiment;
    if (c.isEmpty()) return byExperiment;
    QString text = c;
    text.replace("Global", "All experiments");
    for (const QString &entry : text.split("###"))
    {
        QStringList parts = entry.split("$$$");
        if (parts.size() < 3) continue;
        const QString experiment = parts[0];
        QString name = parts[1];
        const QString raw = parts.mid(2).join("$$$");
        if (name == "Interface / cross sectional area") name = "Interface/cross sectional area";
        if (name == "Saturated hydraulic conductivity") name = "Saturated hydraulic conductivity (ks)";
        QJsonObject val;
        if (raw.contains("%compacted%"))
        {
            QStringList f;
            for (const QString &x : QString(raw).remove("%compacted%").split(";"))
                if (!x.trimmed().isEmpty()) f << x;
            val["value"] = f.value(0);
            if (f.size() > 1) val["unit"] = f[1];
            if (f.size() > 2) val["defaultUnit"] = f.last();
        }
        else
            val["value"] = raw;
        QJsonObject e = byExperiment.value(experiment).toObject();
        e[name] = val;
        byExperiment[experiment] = e;
    }
    return byExperiment;
}

} // namespace

QJsonObject ReadGifm(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
    {
        if (error) *error = QObject::tr("cannot open %1").arg(path);
        return QJsonObject();
    }
    QDataStream in(&f);
    in.setVersion(QDataStream::Qt_4_5);
    QString header;
    in >> header;
    QList<QMap<QString, QVariant>> items;
    in >> items;
    if (in.status() != QDataStream::Ok)
    {
        if (error) *error = QObject::tr("%1 is not a GIFMod model file").arg(path);
        return QJsonObject();
    }
    QJsonArray arr;
    for (const auto &m : items)
    {
        QJsonObject o;
        for (auto it = m.begin(); it != m.end(); ++it)
            o.insert(it.key(), it.key() == "Properties" ? QJsonValue(DecodeProperties(it.value().toString()))
                                                         : ToJson(it.value()));
        arr.append(o);
    }
    return QJsonObject{{"header", header}, {"items", arr}};
}

// ---------------------------------------------------------------------------
// Translation

namespace {

const int kSlots = 40;

const std::map<QString, int> kBlockSetters = {
    {"ks", 0}, {"theta_s", 1}, {"porosity", 1}, {"theta_r", 2}, {"vg_alpha", 3}, {"vg_n", 4},
    {"vg_m", 5}, {"lambda", 6}, {"sc", 7}, {"storativity", 7}, {"depression", 12},
    {"storage_epsilon", 15}, {"storage_n", 16}};
const std::map<QString, int> kConnSetters = {
    {"ks", 0}, {"theta_s", 1}, {"theta_r", 2}, {"vg_alpha", 3}, {"vg_n", 4}, {"vg_m", 5},
    {"lambda", 6}, {"nmanning", 6}, {"flow_exponent", 8}, {"z1", 10}, {"z2", 11},
    {"rating_curve_coeff", 12}, {"rating_curve_power", 13}, {"rating_curve_datum", 14},
    {"diameter", 2}, {"pipe_c", 17}, {"width", 35}};
const std::map<int, QString> kBlockParams = {
    {0, "ks"}, {1, "theta_s"}, {2, "theta_r"}, {3, "vg_alpha"}, {4, "vg_n"}, {5, "vg_m"},
    {6, "lambda"}, {7, "storativity"}, {12, "depression_storage"}, {15, "storage_epsilon"},
    {16, "storage_n"}};
const std::map<int, QString> kLinkParams = {
    {0, "ks"}, {1, "theta_s"}, {2, "theta_r"}, {3, "vg_alpha"}, {4, "vg_n"}, {5, "vg_m"},
    {6, "lambda"}, {7, "storativity"}, {8, "flow_exponent"}, {10, "z1"}, {11, "z2"},
    {12, "rating_curve_coeff"}, {13, "rating_curve_power"}, {14, "rating_curve_datum"},
    {17, "pipe_c"}, {35, "width"}};
const std::map<QString, QString> kConnectorTypes = {
    {"Darcy", "GIFMod_Darcy_connector"}, {"Pipe", "GIFMod_Pipe_connector"},
    {"Normal Flow", "GIFMod_Normal_Flow_connector"}, {"Rating Curve", "GIFMod_Rating_Curve_connector"},
    {"Prescribed flow", "GIFMod_Prescribed_flow_connector"}};

// XString::reform: names are stored with these characters substituted.
const std::pair<const char *, const char *> kGreek[] = {
    {"~alpha", "\u03b1"}, {"~beta", "\u03b2"}, {"~gamma", "\u03b3"}, {"~delta", "\u03b4"},
    {"~epsilon", "\u03b5"}, {"~zeta", "\u03b6"}, {"~eta", "\u03b7"}, {"~theta", "\u03b8"},
    {"~iota", "\u03b9"}, {"~kappa", "\u03ba"}, {"~lambda", "\u03bb"}, {"~mu", "\u03bc"},
    {"~nu", "\u03bd"}, {"~xi", "\u03be"}, {"~omicron", "\u03bf"}, {"~pi", "\u03c0"},
    {"~rho", "\u03c1"}, {"~sigmaf", "\u03c2"}, {"~sigma", "\u03c3"}, {"~tau", "\u03c4"},
    {"~upsilon", "\u03c5"}, {"~phi", "\u03c6"}, {"~chi", "\u03c7"}, {"~psi", "\u03c8"},
    {"~omega", "\u03c9"}, {"~^2", "\u00b2"}, {"~^3", "\u00b3"}, {"~1/4", "\u00bc"},
    {"~1/2", "\u00bd"}, {"~3/4", "\u00be"}, {"~radic", "\u221a"}, {"~degree", "\u00b0"}};

QString Reform(QString x)
{
    for (const auto &g : kGreek) x.replace(QString::fromUtf8(g.first), QString::fromUtf8(g.second));
    return x;
}

// --- units (XString) -------------------------------------------------------

double UnitCoefficient(const QString &expr)
{
    static const QStringList ops = {".", "/", "~^", "~radic", "~^3radic", "^", "~radical", "~^3radical"};
    int pos = expr.size();
    QString op;
    for (const QString &o : ops)
    {
        const int i = expr.indexOf(o);
        if (i >= 0 && i < pos) { pos = i; op = o; }
    }
    if (!op.isEmpty())
    {
        const QString right = expr.mid(pos + op.size());
        const QString left = pos ? expr.left(pos) : QString("1");
        if (op == "^" || op == "~^") return std::pow(UnitCoefficient(left), UnitCoefficient(right));
        if (op == ".") return UnitCoefficient(left) * UnitCoefficient(right);
        if (op == "/") return UnitCoefficient(left) / UnitCoefficient(right);
        if (op == "~radic" || op == "~radical") return UnitCoefficient(left) * std::sqrt(UnitCoefficient(right));
        return UnitCoefficient(left) * std::pow(UnitCoefficient(right), 1 / 3.0);
    }
    bool ok = false;
    const double v = expr.toDouble(&ok);
    if (ok && v != 0) return v;
    static const QStringList ul = {"m", "cm", "mm", "~microm", "km", "in", "ft", "yd", "kg", "g", "ton", "lb", "kip",
                                   "day", "hr", "min", "s", "wk", "L", "N", "~degreeC", "Pa", "J", "W", "si", "SI"};
    static const double cl[] = {1.0, 0.01, 0.001, 1e-6, 1000, 2.54 / 100, 12 * 2.54 / 100, 3 * 12 * 2.54 / 100,
                                1.0, 0.001, 1000, 451.0 / 1000, 451.0,
                                1.0, 1 / 24.0, 1 / 24.0 / 60, 1 / 24.0 / 60 / 60, 7.0, 0.001, 9.81,
                                1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
    const int k = ul.indexOf(expr);
    return k >= 0 ? cl[k] : 1.0;
}

QString ReformBack(QString u)
{
    const std::pair<const char *, const char *> uni[] = {
        {"\u00b2", "~^2"}, {"\u00b3", "~^3"}, {"\u221a", "~radic"}, {"\u00b0", "~degree"},
        {"\u03bc", "~mu"}, {"\u03b8", "~theta"}, {"\u03b1", "~alpha"}, {"\u03bb", "~lambda"}};
    for (const auto &p : uni) u.replace(QString::fromUtf8(p.first), QString::fromUtf8(p.second));
    return u;
}

double ConvertUnit(double v, const QString &from, const QString &to)
{
    if (from.isEmpty() || to.isEmpty() || v == 0) return v;
    return v * UnitCoefficient(ReformBack(from)) / UnitCoefficient(ReformBack(to));
}

// --- property list ---------------------------------------------------------

struct PropRow { QString gui, type, sub, name, code, units, dunit, vtype, deflt; };

QList<QStringList> ReadCsv(const QString &path)
{
    QFile f(path);
    QList<QStringList> rows;
    if (!f.open(QIODevice::ReadOnly)) return rows;
    const QString text = QString::fromLatin1(f.readAll());
    QStringList row;
    QString field;
    bool quoted = false;
    for (int i = 0; i < text.size(); i++)
    {
        const QChar c = text[i];
        if (quoted)
        {
            if (c == '"' && i + 1 < text.size() && text[i + 1] == '"') { field += '"'; i++; }
            else if (c == '"') quoted = false;
            else field += c;
        }
        else if (c == '"') quoted = true;
        else if (c == ',') { row << field; field.clear(); }
        else if (c == '\n' || c == '\r')
        {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') i++;
            row << field; field.clear();
            rows << row; row.clear();
        }
        else field += c;
    }
    if (!field.isEmpty() || !row.isEmpty()) { row << field; rows << row; }
    return rows;
}

class PropList {
public:
    explicit PropList(const QString &path)
    {
        for (const QStringList &r : ReadCsv(path))
        {
            if (r.isEmpty() || r[0].startsWith("//") || r.size() < 11) continue;
            rows.append({r[1], r[2], r[3], r[5], r[6], r[7], r[8], r[9], r[10]});
        }
    }
    QList<PropRow> props(const QString &gui, const QString &type, const QString &sub) const
    {
        QList<PropRow> out;
        for (const PropRow &r : rows)
            if (r.gui == gui && (r.type == "*" || r.type == type) && (r.sub == "*" || r.sub == sub))
                out.append(r);
        return out;
    }
    bool empty() const { return rows.isEmpty(); }
private:
    QList<PropRow> rows;
};

QString DefaultValue(const PropRow &r)
{
    const QString d = r.deflt;
    if (d == "!" || d.isEmpty() || d.startsWith("populate") || d.startsWith("...")) return QString();
    if (d.contains(';')) return d.split(';')[0].trimmed();
    return d;
}

double ToFloat(const QString &s)
{
    bool ok = false;
    const double v = s.trimmed().toDouble(&ok);
    return ok ? v : 0.0;
}

QString Num(double v) { return QString::number(v, 'g', 15); }

QString Clean(QString name) { return name.replace(',', ' ').replace(';', ' ').replace('=', '-'); }

// A GIFMod GUI object with GIFMod's property lookup (Node::val).
class GObject {
public:
    GObject() = default;
    GObject(const QJsonObject &it, const PropList &plist, const QString &experiment) : item(it)
    {
        type = it["Type"].toString();
        sub = it["SubType"].toString();
        rows = plist.props(it["GUI"].toString(), type, sub);
        const QJsonObject props = it["Properties"].toObject();
        for (const QString &exp : {QString("All experiments"), experiment})
        {
            const QJsonObject p = props[exp].toObject();
            for (auto i = p.begin(); i != p.end(); ++i) stored[i.key().toLower()] = i.value().toObject();
        }
    }
    QStringList codes() const
    {
        QStringList out;
        QSet<QString> seen;
        for (const PropRow &r : rows)
            if (!seen.contains(r.code.toLower())) { seen.insert(r.code.toLower()); out << r.code; }
        return out;
    }
    QString val(const QString &code) const
    {
        const PropRow *row = nullptr;
        for (const PropRow &r : rows)
            if (r.code.compare(code, Qt::CaseInsensitive) == 0) { row = &r; break; }
        if (!row) return QString();
        auto s = stored.find(Reform(row->name).toLower());
        if (s == stored.end()) s = stored.find(row->name.toLower());
        if (s == stored.end()) return DefaultValue(*row);
        const QString v = s->second["value"].toString();
        const QString unit = s->second["unit"].toString();
        if (!v.isEmpty() && !unit.isEmpty())
        {
            const double f = ToFloat(v);
            if (f != 0)
            {
                QString du = s->second["defaultUnit"].toString();
                if (du.isEmpty()) du = row->dunit;
                return Num(ConvertUnit(f, unit, du));
            }
        }
        return v;
    }
    double fval(const QString &code) const { return ToFloat(val(code)); }

    QJsonObject item;
    QString type, sub;
private:
    QList<PropRow> rows;
    std::map<QString, QJsonObject> stored;
};

struct Block {
    GObject g;
    QString name, type;
    double fs[kSlots] = {0};
    double A = 0, V = 0, S = 0, z0 = 0, vapor = 0, bd = 1;
    QStringList inflow, et;
    bool rain = false;
    QString hs;
    QStringList warnings;

    void set(const QString &code, double v)
    {
        const QString c = code.toLower();
        if (c == "a" || c == "area") A = v;
        else if (c == "v") V = v;
        else if (c == "s") S = v;
        else if (c == "z0") z0 = v;
        else if (c == "se") S = V * (v * (fs[1] - fs[2]) + fs[2]);
        else if (c == "theta") S = V * v;
        else if (c == "vapor_diffusion") vapor = v;
        else if (c == "bulk_density" || c == "bd") bd = v;
        else if (c == "depth") V = A * v;
        else if (c == "h0") S = A * v * fs[1];
        else if (kBlockSetters.count(c)) fs[kBlockSetters.at(c)] = v;
    }

    void build()
    {
        fs[7] = 0.01; fs[1] = 1.0; fs[15] = 0.01; fs[16] = 2.0;
        set("a", g.fval("a"));
        set("v", g.fval("v"));
        if (V == 0) set("v", A * g.fval("depth"));
        QStringList codes;
        for (const QString &c : g.codes())
            if (c.toLower() != "a" && c.toLower() != "v") codes << c;
        if (codes.removeAll("theta_s")) codes.prepend("theta_s");
        for (const QString &code : codes)
        {
            const QString v = g.val(code);
            if (!v.isEmpty() && v != ".") set(code, ToFloat(v));
            if (code == "precipitation") rain = QStringList({"yes", "1", "true"}).contains(v.trimmed().toLower());
            if (code == "inflow" && !v.isEmpty() && v != ".") inflow << v;
            if (code == "h_s_expression" && !v.trimmed().isEmpty()) hs = v.trimmed();
            if (code == "evapotranspiration" && !v.isEmpty()) et << v;
            if ((code == "buildup" || code == "externalflux") && !v.isEmpty())
                warnings << QString("%1: property %2=%3 is not translated yet").arg(name, code, v);
        }
        if (type == "Pond" || type == "Stream" || type == "Catchment") { set("bd", 1); set("depth", 1); }
        if (fs[5] == 0 && fs[4] != 0) fs[5] = 1 - 1.0 / fs[4];
        if (fs[4] == 0 && fs[5] != 0) fs[4] = 1.0 / (1.0 - fs[5]);
    }
};

struct Connector {
    GObject g;
    QString name, type, src, dst;
    double fp[kSlots] = {0};
    double A = 0, d = 0;
    QString flowExpr, areaExpr, preFlow;

    void build()
    {
        fp[10] = fp[11] = -1000000.0;
        fp[8] = 0.6667;
        for (const QString &code : g.codes())
        {
            const QString v = g.val(code);
            if (v.isEmpty()) continue;
            const QString c = code.toLower();
            const double f = ToFloat(v);
            if (c == "a" || c == "area") A = f;
            else if (c == "d") d = f;
            else if (c == "dam") fp[10] = fp[11] = f;
            else if (c == "diameter") { fp[2] = f; A = M_PI * (f / 2) * (f / 2); }
            else if (kConnSetters.count(c)) fp[kConnSetters.at(c)] = f;
        }
        flowExpr = g.val("flow_expression").trimmed();
        areaExpr = g.val("area_expression").trimmed();
        if (type == "Prescribed flow") preFlow = g.val("pre_flow_filename").trimmed();
    }
};

QString Resolve(const QString &path, const QString &dir)
{
    if (path.isEmpty() || QFileInfo(path).isAbsolute()) return path;
    return QDir(dir).absoluteFilePath(path);
}

// GIFMod time-series-set file -> two-column CSV of the named column.
QString ConvertSeries(const QString &path, const QString &outDir, const QString &modelDir,
                      const QString &column, QStringList *warnings)
{
    const QString src = Resolve(path, modelDir);
    QFile f(src);
    if (!f.open(QIODevice::ReadOnly))
    {
        *warnings << QObject::tr("time series %1 was not found").arg(src);
        return src;
    }
    QStringList names;
    QList<QStringList> rows;
    for (const QString &line : QString::fromLatin1(f.readAll()).split('\n'))
    {
        QStringList s;
        for (const QString &x : line.trimmed().split(',')) s << x.trimmed();
        if (s.isEmpty() || s[0].isEmpty()) continue;
        const QString h = s[0].toLower();
        if (s[0].startsWith("//"))
        {
            if (names.isEmpty()) for (int i = 1; i < s.size(); i += 2) names << s[i];
            continue;
        }
        if (h.endsWith("names") || h.endsWith("name")) { names = s.mid(1); continue; }
        if (h.endsWith("units") || h.endsWith("unit")) continue;
        rows << s;
    }
    int k = 0;
    for (int i = 0; i < names.size(); i++)
        if (names[i].toLower() == column) { k = i; break; }
    const QString out = QDir(outDir).absoluteFilePath(
        QString("gifmod_%1_%2.csv").arg(QFileInfo(src).completeBaseName(), column));
    QFile o(out);
    if (o.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QTextStream ts(&o);
        for (const QStringList &r : rows)
            if (r.size() > 2 * k + 1 && !r[2 * k].isEmpty() && !r[2 * k + 1].isEmpty())
                ts << r[2 * k] << "," << r[2 * k + 1] << "\n";
    }
    return out;
}

QString ConstantSeries(const QString &outDir, const QString &code, double value)
{
    const QString path = QDir(outDir).absoluteFilePath(QString("gifmod_constant_%1.txt").arg(code));
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text))
        QTextStream(&f) << "-100000," << Num(value) << "\n1000000," << Num(value) << "\n";
    return path;
}

} // namespace

bool ToScript(const QJsonObject &model, const QString &modelDir, const QString &outDir,
              const QString &resourceDir, const QString &experimentIn, ImportResult *out,
              QString *error)
{
    const PropList plist(QDir(resourceDir).absoluteFilePath("GIFModGUIPropList.csv"));
    if (plist.empty())
    {
        if (error) *error = QObject::tr("GIFModGUIPropList.csv was not found in %1").arg(resourceDir);
        return false;
    }
    QFile cf(QDir(resourceDir).absoluteFilePath("gifmod_components.json"));
    if (!cf.open(QIODevice::ReadOnly))
    {
        if (error) *error = QObject::tr("gifmod_components.json was not found in %1").arg(resourceDir);
        return false;
    }
    const QJsonObject comps = QJsonDocument::fromJson(cf.readAll()).object();

    const QJsonArray items = model["items"].toArray();
    QStringList exps;
    for (const QJsonValue &v : items)
        if (v.toObject()["GUI"].toString() == "Graphic Widget")
            for (const QJsonValue &e : v.toObject()["Experiments"].toArray()) exps << e.toString();
    if (exps.isEmpty()) exps << "experiment1";
    const QString experiment = experimentIn.isEmpty() ? exps[0] : experimentIn;
    out->experiments = exps;
    out->experiment = experiment;
    QStringList &warn = out->warnings;

    std::map<QString, Block> blocks;
    QStringList blockOrder;
    std::map<QString, GObject> ents;
    for (const QJsonValue &v : items)
    {
        const QJsonObject it = v.toObject();
        if (it["GUI"].toString() == "Block")
        {
            Block b;
            b.g = GObject(it, plist, experiment);
            b.name = it["Name"].toString();
            b.type = b.g.type;
            b.build();
            warn << b.warnings;
            blocks[b.name] = b;
            blockOrder << b.name;
        }
        else if (it["GUI"].toString() == "Entity")
            ents[it["Name"].toString()] = GObject(it, plist, experiment);
    }
    QList<Connector> conns;
    for (const QJsonValue &v : items)
    {
        const QJsonObject it = v.toObject();
        if (it["GUI"].toString() != "Connector") continue;
        Connector c;
        c.g = GObject(it, plist, experiment);
        c.name = it["Name"].toString();
        c.type = c.g.type;
        c.src = it["Source Node"].toString();
        c.dst = it["Dest Node"].toString();
        if (!blocks.count(c.src) || !blocks.count(c.dst))
        {
            warn << QObject::tr("%1: connector end not found").arg(c.name);
            continue;
        }
        c.build();
        conns << c;
    }

    auto ent = [&](const QString &n) -> const GObject * { auto i = ents.find(n); return i == ents.end() ? nullptr : &i->second; };
    const GObject *proj = ent("Project settings"), *solver = ent("Solver settings"), *climate = ent("Climate settings");
    QStringList L;
    L << "loadtemplate; filename = main_components.json"
      << "addtemplate; filename = gifmod_components.json";
    L << QString("setvalue; object=system, quantity=simulation_start_time, value=%1").arg(Num(proj ? proj->fval("time_min") : 0))
      << QString("setvalue; object=system, quantity=simulation_end_time, value=%1").arg(Num(proj ? proj->fval("time_max") : 1))
      << QString("setvalue; object=system, quantity=initial_time_step, value=%1").arg(Num(solver ? solver->fval("dt") : 0.01));

    QStringList rainFiles;
    if (climate)
        for (const QString &f : climate->val("precipitation").split(';'))
            if (!f.trimmed().isEmpty()) rainFiles << Resolve(f.trimmed(), modelDir);
    if (rainFiles.size() > 1)
        warn << QObject::tr("only the first of %1 precipitation files is used").arg(rainFiles.size());
    if (!rainFiles.isEmpty())
        L << QString("create source;type=Precipitation,name=Precipitation,timeseries=%1").arg(rainFiles[0]);

    std::set<QString> etNames, createdEt;
    for (const QString &n : blockOrder)
    {
        const Block &b = blocks[n];
        if (b.et.isEmpty()) continue;
        if (b.et.size() > 1) warn << QObject::tr("%1: only the first of several evapotranspiration models is used").arg(b.name);
        etNames.insert(b.et[0]);
        if (!b.g.val("light_reduction_factor").isEmpty() && std::fabs(b.g.fval("light_reduction_factor") - 1) > 1e-12)
            warn << QObject::tr("%1: light_reduction_factor is not translated yet").arg(b.name);
    }
    for (const QString &name : etNames)
    {
        const GObject *e = ent(name);
        if (!e) { warn << QObject::tr("evapotranspiration model %1 not found").arg(name); continue; }
        const QString sub = e->sub.toLower();
        const QMap<QString, QString> types = {{"penman", "GIFMod_ET_Penman"}, {"priestley-taylor", "GIFMod_ET_Priestley_Taylor"},
                                              {"aerodynamic", "GIFMod_ET_Aerodynamic"}, {"time series", "GIFMod_ET_Time_Series"}};
        if (!types.contains(sub)) { warn << QObject::tr("evapotranspiration model %1 (%2) is not translated yet").arg(name, e->sub); continue; }
        const QString t = types[sub];
        QStringList kv = {"type=" + t, "name=" + Clean(name)};
        if (t == "GIFMod_ET_Time_Series")
            kv << "time_series=" + Resolve(e->val("time_series"), modelDir);
        else
        {
            const QList<std::tuple<QString, QString, double>> files = {
                {"temperature", "temperature", 20.0}, {"solar_radiation", "light", 0.0},
                {"wind", "wind", 0.0}, {"humidity", "humidity", 0.0}};
            for (const auto &[q, code, dflt] : files)
            {
                QString f = climate ? climate->val(code) : QString();
                f = f.isEmpty() ? ConstantSeries(outDir, code, dflt) : Resolve(f, modelDir);
                kv << q + "=" + f;
            }
            kv << "coefficient_wind=" + Num(e->fval("coefficient"))
               << "coefficient_light=" + Num(e->fval("coefficient_light"));
            const QString psy = e->val("psychrometric_constant");
            kv << "psychrometric_constant=" + Num(psy.isEmpty() ? 66.0 : ToFloat(psy));
        }
        L << "create source;" + kv.join(',');
        createdEt.insert(name);
    }

    for (const QString &n : blockOrder)
    {
        const Block &b = blocks[n];
        const QString t = "GIFMod_" + b.type;
        if (!comps.contains(t)) { warn << QObject::tr("%1: block type %2 is not translated yet").arg(b.name, b.type); continue; }
        QStringList kv = {"type=" + t, "name=" + Clean(b.name), "area=" + Num(b.A), "volume=" + Num(b.V),
                          "bottom_elevation=" + Num(b.z0), "Storage=" + Num(b.S),
                          "vapor_diffusion=" + Num(b.vapor), "bulk_density=" + Num(b.bd)};
        for (const auto &[slot, q] : kBlockParams) kv << q + "=" + Num(b.fs[slot]);
        if (!b.hs.isEmpty()) kv << "h_s_expression=" + b.hs;
        if (!b.et.isEmpty() && createdEt.count(b.et[0])) kv << "Evapotranspiration=" + Clean(b.et[0]);
        if (!rainFiles.isEmpty() && b.rain && comps[t].toObject().contains("Precipitation")) kv << "Precipitation=Precipitation";
        kv << "x=" + Num(b.g.item["X"].toDouble()) << "y=" + Num(b.g.item["Y"].toDouble())
           << "_width=" + Num(b.g.item.contains("Width") ? b.g.item["Width"].toDouble() : 200)
           << "_height=" + Num(b.g.item.contains("Height") ? b.g.item["Height"].toDouble() : 200);
        if (!b.inflow.isEmpty())
        {
            if (b.inflow.size() > 1) warn << QObject::tr("%1: only the first of %2 inflow files is used").arg(b.name).arg(b.inflow.size());
            kv << "inflow=" + ConvertSeries(b.inflow[0], outDir, modelDir, "flow", &warn);
        }
        L << "create block;" + kv.join(',');
    }

    for (const Connector &c : conns)
    {
        const Block &s = blocks[c.src], &d = blocks[c.dst];
        QString t;
        if (kConnectorTypes.count(c.type) && c.flowExpr.isEmpty())
            t = kConnectorTypes.at(c.type);
        else
        {
            if (!QStringList({"Default", "", "Userdefined"}).contains(c.type) && c.flowExpr.isEmpty())
                warn << QObject::tr("%1: connector type %2 is not translated yet").arg(c.name, c.type);
            // Direction and fixed/variable area are chosen when the model runs.
            t = QString("GIFMod_%1_%2").arg(s.type, d.type);
            if (!comps.contains(t) && comps.contains(t + "_up")) t += "_up";
        }
        if (!comps.contains(t)) { warn << QObject::tr("%1: no GIFMod connector type %2").arg(c.name, t); continue; }
        const QJsonObject spec = comps[t].toObject();
        QStringList kv = {"from=" + Clean(c.src), "to=" + Clean(c.dst), "type=" + t, "name=" + Clean(c.name)};
        if (t == "GIFMod_Prescribed_flow_connector")
        {
            if (!c.preFlow.isEmpty()) kv << "prescribed_flow=" + ConvertSeries(c.preFlow, outDir, modelDir, "flow", &warn);
            else warn << QObject::tr("%1: prescribed-flow connector without a file").arg(c.name);
        }
        if (spec["area"].toObject()["type"].toString() == "value") kv << "area=" + Num(c.A);
        if (spec.contains("length")) kv << "length=" + Num(c.d);
        std::map<int, QString> names = kLinkParams;
        const QString formula = spec["gifmod_formula"].toObject()["default"].toString() + c.flowExpr;
        if (formula.contains("f[85]") || formula.contains("f[58]")) names[6] = "n_manning";
        if (c.type == "Pipe") names[2] = "diameter";
        for (const auto &[slot, q] : names)
            if (spec.contains(q) && spec[q].toObject()["type"].toString() == "value")
                kv << q + "=" + Num(c.fp[slot]);
        if (!c.flowExpr.isEmpty()) kv << "flow_expression=" + c.flowExpr;
        if (!c.areaExpr.isEmpty()) kv << "area_expression=" + c.areaExpr;
        L << "create link;" + kv.join(',');
    }
    out->script = L.join('\n') + "\n";
    return true;
}

} // namespace legacy
