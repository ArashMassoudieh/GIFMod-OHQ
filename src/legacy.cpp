#include "legacy.h"

#include "System.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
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

// ---------------------------------------------------------------------------
// Writer

namespace {

using Items = QList<QMap<QString, QVariant>>;
using Values = std::map<QString, QString>;   // OHQ quantity -> value text

bool ReadRaw(const QString &path, QString *header, Items *items)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QDataStream in(&f);
    in.setVersion(QDataStream::Qt_4_5);
    in >> *header >> *items;
    return in.status() == QDataStream::Ok;
}

// "create block;k=v,k=v" lines of an imported script, by object name.
void ParseScript(const QString &script, std::map<QString, Values> *blocks, std::map<QString, Values> *links)
{
    for (const QString &line : script.split('\n'))
    {
        const bool isBlock = line.startsWith("create block;"), isLink = line.startsWith("create link;");
        if (!isBlock && !isLink) continue;
        Values v;
        for (const QString &kv : line.mid(line.indexOf(';') + 1).split(','))
        {
            const int e = kv.indexOf('=');
            if (e > 0) v[kv.left(e).trimmed()] = kv.mid(e + 1).trimmed();
        }
        (isBlock ? *blocks : *links)[v["name"]] = v;
    }
}

Values CurrentValues(Object *o)
{
    Values v;
    QuanSet *vars = o->GetVars();
    for (auto it = vars->const_begin(); it != vars->const_end(); ++it)
    {
        v[QString::fromStdString(it->first)] = QString::fromStdString(o->Variable(it->first)->GetProperty());
    }
    v["name"] = QString::fromStdString(o->GetName());
    return v;
}

double D(const Values &v, const char *k)
{
    auto it = v.find(k);
    return it == v.end() ? 0.0 : ToFloat(it->second);
}
QString S(const Values &v, const char *k)
{
    auto it = v.find(k);
    return it == v.end() ? QString() : it->second.trimmed();
}

struct GVal { QString code; QString text; bool numeric; double num; };

// OHQ values of a block -> GIFMod property codes (inverse of Block::build).
QList<GVal> BlockCodes(const QString &type, const Values &v)
{
    QList<GVal> out;
    auto n = [&](const QString &code, double x) { out.append({code, Num(x), true, x}); };
    const bool surface = type == "Pond" || type == "Stream" || type == "Catchment";
    const double A = D(v, "area"), V = D(v, "volume"), S0 = D(v, "Storage");
    n("a", A);
    n("z0", D(v, "bottom_elevation"));
    if (surface)
        n("h0", A != 0 ? S0 / A / (D(v, "theta_s") != 0 ? D(v, "theta_s") : 1) : 0);
    else
    {
        n("depth", A != 0 ? V / A : 0);
        n("theta", V != 0 ? S0 / V : 0);
    }
    const std::pair<const char *, const char *> params[] = {
        {"ks", "ks"}, {"theta_s", "theta_s"}, {"theta_r", "theta_r"}, {"vg_alpha", "vg_alpha"},
        {"vg_n", "vg_n"}, {"vg_m", "vg_m"}, {"lambda", "lambda"}, {"storativity", "storativity"},
        {"depression_storage", "depression"}, {"vapor_diffusion", "vapor_diffusion"}, {"bulk_density", "bd"}};
    for (const auto &[q, code] : params)
        if (v.count(q)) n(code, D(v, q));
    out.append({"h_s_expression", S(v, "h_s_expression"), false, 0});
    return out;
}

QList<GVal> LinkCodes(const Values &v)
{
    QList<GVal> out;
    auto n = [&](const QString &code, double x) { out.append({code, Num(x), true, x}); };
    if (v.count("area")) n("a", D(v, "area"));
    if (v.count("length")) n("d", D(v, "length"));
    const std::pair<const char *, const char *> params[] = {
        {"ks", "ks"}, {"theta_s", "theta_s"}, {"theta_r", "theta_r"}, {"vg_alpha", "vg_alpha"},
        {"vg_n", "vg_n"}, {"vg_m", "vg_m"}, {"lambda", "lambda"}, {"n_manning", "nmanning"},
        {"flow_exponent", "flow_exponent"}, {"rating_curve_coeff", "rating_curve_coeff"},
        {"rating_curve_power", "rating_curve_power"}, {"rating_curve_datum", "rating_curve_datum"},
        {"diameter", "diameter"}, {"pipe_c", "pipe_c"}, {"width", "width"}};
    for (const auto &[q, code] : params)
        if (v.count(q)) n(code, D(v, q));
    if (v.count("z1") && D(v, "z1") > -999999) n("dam", D(v, "z1"));
    out.append({"flow_expression", S(v, "flow_expression"), false, 0});
    out.append({"area_expression", S(v, "area_expression"), false, 0});
    return out;
}

bool Same(const GVal &a, const GVal &b)
{
    if (a.numeric && b.numeric)
        return std::fabs(a.num - b.num) <= 1e-9 * std::max(1.0, std::fabs(b.num));
    return a.text == b.text;
}

// Ordered (experiment, name, raw) entries of a PropList::compact() string.
struct PropEntries {
    QList<std::tuple<QString, QString, QString>> e;
    explicit PropEntries(const QString &c)
    {
        if (c.isEmpty()) return;
        for (const QString &entry : c.split("###"))
        {
            const QStringList p = entry.split("$$$");
            if (p.size() >= 3) e.append({p[0], p[1], p.mid(2).join("$$$")});
        }
    }
    void set(const QString &exp, const QString &name, const QString &raw)
    {
        bool found = false;
        for (auto &[x, n, r] : e)
            if (x == exp && n == name) { r = raw; found = true; }
        if (!found) e.append({exp, name, raw});
    }
    QString compact() const
    {
        QStringList out;
        for (const auto &[x, n, r] : e) out << x + "$$$" + n + "$$$" + r;
        return out.join("###");
    }
};

// Text GIFMod stores for a value of property row r.
QString RawValue(const PropRow &r, const QString &value)
{
    if (r.dunit.isEmpty() || r.dunit == "!" || r.units.isEmpty() || r.units == "!")
        return value;
    QString list;
    for (const QString &u : r.units.split(';')) list += Reform(u) + ";";
    const QString du = Reform(r.dunit);
    return "%compacted%" + value + ";" + du + ";" + list + du + ";";
}

const PropRow *FindRow(const QList<PropRow> &rows, const QString &code)
{
    for (const PropRow &r : rows)
        if (r.code.compare(code, Qt::CaseInsensitive) == 0) return &r;
    return nullptr;
}

QString LinkGifmodType(const QString &ohqType)
{
    for (const auto &[g, t] : kConnectorTypes)
        if (t == ohqType) return g;
    return "Default";
}

// What GIFMod gives an object that has no stored properties (its defaults).
Values DefaultBlockValues(const QString &type, const QString &sub, const PropList &plist, const QString &experiment)
{
    Block b;
    b.g = GObject(QJsonObject{{"GUI", "Block"}, {"Type", type}, {"SubType", sub}}, plist, experiment);
    b.type = type;
    b.build();
    Values v{{"area", Num(b.A)}, {"volume", Num(b.V)}, {"bottom_elevation", Num(b.z0)}, {"Storage", Num(b.S)},
             {"vapor_diffusion", Num(b.vapor)}, {"bulk_density", Num(b.bd)}};
    for (const auto &[slot, q] : kBlockParams) v[q] = Num(b.fs[slot]);
    return v;
}

Values DefaultLinkValues(const QString &type, const QString &sub, const PropList &plist, const QString &experiment)
{
    Connector c;
    c.g = GObject(QJsonObject{{"GUI", "Connector"}, {"Type", type}, {"SubType", sub}}, plist, experiment);
    c.type = type;
    c.build();
    Values v{{"area", Num(c.A)}, {"length", Num(c.d)}};
    for (const auto &[slot, q] : kLinkParams) v[q] = Num(c.fp[slot]);
    v["n_manning"] = Num(c.fp[6]);
    v["diameter"] = Num(c.fp[2]);
    return v;
}

} // namespace

bool WriteGifm(System *sys, const QString &path, const QString &original,
               const QString &resourceDir, const QString &experimentIn,
               QStringList *warnings, QString *error)
{
    QStringList dummy;
    QStringList &warn = warnings ? *warnings : dummy;
    const PropList plist(QDir(resourceDir).absoluteFilePath("GIFModGUIPropList.csv"));
    const QString source = original.isEmpty() ? QDir(resourceDir).absoluteFilePath("gifmod_template.GIFM") : original;
    QString header;
    Items items;
    if (!ReadRaw(source, &header, &items))
    {
        if (error) *error = QObject::tr("cannot read %1").arg(source);
        return false;
    }

    // What the original gives, to write only what changed.
    std::map<QString, Values> baseBlocks, baseLinks;
    QStringList exps;
    QString experiment = experimentIn;
    {
        QString err;
        const QJsonObject model = ReadGifm(source, &err);
        ImportResult r;
        if (!model.isEmpty() && ToScript(model, QFileInfo(source).absolutePath(), QDir::tempPath(), resourceDir,
                                         experimentIn, &r, &err))
        {
            ParseScript(r.script, &baseBlocks, &baseLinks);
            exps = r.experiments;
            experiment = r.experiment;
        }
    }
    if (exps.isEmpty()) exps << (experiment.isEmpty() ? QString("experiment1") : experiment);
    if (experiment.isEmpty()) experiment = exps[0];
    const bool allExperiments = exps.size() == 1;
    if (original.isEmpty()) baseBlocks.clear(), baseLinks.clear();

    auto setProps = [&](QMap<QString, QVariant> &item, const QList<PropRow> &rows,
                        const QList<GVal> &now, const QList<GVal> *before, const QString &objname) {
        PropEntries pe(item.value("Properties").toString());
        for (const GVal &g : now)
        {
            const GVal *b = nullptr;
            if (before)
                for (const GVal &x : *before) if (x.code == g.code) b = &x;
            if (b && Same(g, *b)) continue;
            if (!b && ((g.numeric && g.num == 0) || (!g.numeric && g.text.isEmpty()))) continue;
            const PropRow *r = FindRow(rows, g.code);
            if (!r)
            {
                warn << QObject::tr("%1: GIFMod has no property for %2; not saved").arg(objname, g.code);
                continue;
            }
            const QString name = Reform(r->name).toLower();
            const QString raw = RawValue(*r, g.text);
            if (allExperiments) pe.set("All experiments", name, raw);
            pe.set(experiment, name, raw);
        }
        item["Properties"] = pe.compact();
    };

    // Index the original's blocks and connectors.
    std::map<QString, int> blockItem, linkItem;
    for (int i = 0; i < items.size(); i++)
    {
        const QString gui = items[i].value("GUI").toString();
        // OHQ names have ',', ';' and '=' replaced (Clean); match on that form.
        if (gui == "Block") blockItem[Clean(items[i].value("Name").toString())] = i;
        if (gui == "Connector") linkItem[Clean(items[i].value("Name").toString())] = i;
    }
    std::set<int> keep;
    Items added;

    for (unsigned int i = 0; i < sys->BlockCount(); i++)
    {
        Object *o = sys->block(i);
        const QString name = QString::fromStdString(o->GetName());
        static const QRegularExpression re("^GIFMod_([A-Za-z]+?)(_(table|custom)_\\d+)?$");
        const auto m = re.match(QString::fromStdString(o->GetType()));
        if (!m.hasMatch())
        {
            warn << QObject::tr("%1: not a GIFMod block, not saved").arg(name);
            continue;
        }
        const QString type = m.captured(1);
        const Values now = CurrentValues(o);
        QMap<QString, QVariant> item;
        const bool exists = blockItem.count(name);
        if (exists)
        {
            item = items[blockItem[name]];
            keep.insert(blockItem[name]);
        }
        else
        {
            // GIFMod's own subtypes: soils have texture classes, of which only
            // "Userdefined" takes every parameter from the user.
            item["GUI"] = "Block"; item["Name"] = name; item["Type"] = type;
            item["SubType"] = type == "Soil" ? QString("Userdefined") : type;
            item["Connector Names"] = QStringList(); item["Constituent Initial Conditions"] = QStringList();
            item["Nutrient Half Saturation Constants"] = QStringList(); item["Particle Initial Conditions"] = QStringList();
        }
        if (item.value("Type").toString() != type)
            warn << QObject::tr("%1: block type changed from %2 to %3").arg(name, item.value("Type").toString(), type);
        item["Type"] = type;
        item["X"] = D(now, "x"); item["Y"] = D(now, "y");
        item["Width"] = int(D(now, "_width")); item["Height"] = int(D(now, "_height"));
        const QList<PropRow> rows = plist.props("Block", type, item.value("SubType").toString());
        QList<GVal> cur = BlockCodes(type, now);
        cur << GVal{"x", Num(D(now, "x")), true, D(now, "x")} << GVal{"y", Num(D(now, "y")), true, D(now, "y")};
        QList<GVal> before;
        const bool haveBase = exists && baseBlocks.count(name);
        if (!haveBase)
            before = BlockCodes(type, DefaultBlockValues(type, item.value("SubType").toString(), plist, experiment));
        if (haveBase)
        {
            before = BlockCodes(type, baseBlocks[name]);
            before << GVal{"x", Num(D(baseBlocks[name], "x")), true, D(baseBlocks[name], "x")}
                   << GVal{"y", Num(D(baseBlocks[name], "y")), true, D(baseBlocks[name], "y")};
        }
        setProps(item, rows, cur, &before, name);
        if (exists) items[blockItem[name]] = item;
        else added << item;
    }

    std::map<QString, QStringList> connectorNames;
    std::map<QString, QString> blockName;   // OHQ name -> GIFMod name
    for (const auto &[clean, idx] : blockItem) blockName[clean] = items[idx].value("Name").toString();
    for (unsigned int i = 0; i < sys->LinksCount(); i++)
    {
        Link *l = sys->link(i);
        const QString name = QString::fromStdString(l->GetName());
        if (l->s_Block_No() >= sys->BlockCount() || l->e_Block_No() >= sys->BlockCount()) continue;
        QString from = QString::fromStdString(sys->block(l->s_Block_No())->GetName());
        QString to = QString::fromStdString(sys->block(l->e_Block_No())->GetName());
        if (blockName.count(from)) from = blockName[from];
        if (blockName.count(to)) to = blockName[to];
        if (QString::fromStdString(l->GetType()).left(7) != "GIFMod_")
        {
            warn << QObject::tr("%1: not a GIFMod connector, not saved").arg(name);
            continue;
        }
        const Values now = CurrentValues(l);
        QMap<QString, QVariant> item;
        const bool exists = linkItem.count(name);
        if (exists)
        {
            item = items[linkItem[name]];
            keep.insert(linkItem[name]);
        }
        else
        {
            item["GUI"] = "Connector"; item["Name"] = name; item["Arrow Size"] = 10.0;
            item["Type"] = LinkGifmodType(QString::fromStdString(l->GetType()));
            const QString ts = QString::fromStdString(sys->block(l->s_Block_No())->GetType());
            const QString td = QString::fromStdString(sys->block(l->e_Block_No())->GetType());
            auto porous = [](const QString &t) { return t.contains("Soil") || t.contains("Darcy") || t.contains("Storage"); };
            item["SubType"] = item["Type"].toString() != "Default" ? QString("*")
                              : (porous(ts) || porous(td)) ? QString("Porous") : QString("non-Porous");
        }
        item["Source Node"] = from;
        item["Dest Node"] = to;
        connectorNames[from] << item.value("Name").toString();
        connectorNames[to] << item.value("Name").toString();
        const QList<PropRow> rows = plist.props("Connector", item.value("Type").toString(), item.value("SubType").toString());
        Values nowFixed = now;
        if (D(now, "length") == 0)
        {   // GIFMod refuses to run a connector without a length; write the
            // length its engine would derive (Medium.cpp).
            Object *a = sys->block(l->s_Block_No()), *b = sys->block(l->e_Block_No());
            auto val = [](Object *o, const char *q) { return o->HasQuantity(q) ? ToFloat(QString::fromStdString(o->Variable(q)->GetProperty())) : 0.0; };
            const QString ta = QString::fromStdString(a->GetType()), tb = QString::fromStdString(b->GetType());
            const bool sa = ta.startsWith("GIFMod_Soil"), sb = tb.startsWith("GIFMod_Soil");
            double d = 0;
            if (ta.section('_', 1, 1) == tb.section('_', 1, 1)) d = std::fabs(val(a, "bottom_elevation") - val(b, "bottom_elevation"));
            else if (sa && val(a, "area") != 0) d = val(a, "volume") / val(a, "area") / 2;
            else if (sb && val(b, "area") != 0) d = val(b, "volume") / val(b, "area") / 2;
            if (d > 0) nowFixed["length"] = Num(d);
            else warn << QObject::tr("%1: connector length is 0; GIFMod needs a length").arg(name);
        }
        const QList<GVal> cur = LinkCodes(nowFixed);
        QList<GVal> before;
        const bool haveBase = exists && baseLinks.count(name);
        before = haveBase ? LinkCodes(baseLinks[name])
                          : LinkCodes(DefaultLinkValues(item.value("Type").toString(), item.value("SubType").toString(), plist, experiment));
        setProps(item, rows, cur, &before, name);
        if (exists) items[linkItem[name]] = item;
        else added << item;
    }

    // Settings
    for (int i = 0; i < items.size(); i++)
    {
        const QString n = items[i].value("Name").toString();
        if (items[i].value("GUI").toString() != "Entity") continue;
        if (n != "Project settings" && n != "Solver settings") continue;
        QList<GVal> cur, before;
        for (unsigned int k = 0; k < sys->SettingsCount(); k++)
        {
            Object *st = sys->Setting(k);
            auto num = [&](const char *q) { return st->HasQuantity(q) ? ToFloat(QString::fromStdString(st->Variable(q)->GetProperty())) : NAN; };
            if (n == "Project settings")
            {
                if (!std::isnan(num("simulation_start_time"))) cur << GVal{"time_min", Num(num("simulation_start_time")), true, num("simulation_start_time")};
                if (!std::isnan(num("simulation_end_time"))) cur << GVal{"time_max", Num(num("simulation_end_time")), true, num("simulation_end_time")};
            }
            else if (!std::isnan(num("initial_time_step")))
                cur << GVal{"dt", Num(num("initial_time_step")), true, num("initial_time_step")};
        }
        GObject g(QJsonObject{{"GUI", "Entity"}, {"Type", n}, {"SubType", n},
                              {"Properties", DecodeProperties(items[i].value("Properties").toString())}}, plist, experiment);
        for (const GVal &c : cur) before << GVal{c.code, g.val(c.code), true, g.fval(c.code)};
        setProps(items[i], plist.props("Entity", n, n), cur, &before, n);
    }

    // Drop blocks and connectors that were deleted, then add the new ones.
    Items out;
    for (int i = 0; i < items.size(); i++)
    {
        const QString gui = items[i].value("GUI").toString();
        if ((gui == "Block" || gui == "Connector") && !keep.count(i)) continue;
        out << items[i];
    }
    // New objects go before the first entity, as GIFMod writes them.
    int at = out.size();
    for (int i = 0; i < out.size(); i++)
        if (out[i].value("GUI").toString() == "Entity") { at = i; break; }
    for (const auto &a : added) out.insert(at++, a);

    QMap<QString, QVariant> blockIndex{{"GUI", "Block Index"}}, linkIndex{{"GUI", "Connector Index"}};
    int nb = 0, nl = 0;
    for (auto &item : out)
    {
        if (item.value("GUI").toString() == "Block")
        {
            item["Connector Names"] = connectorNames[item.value("Name").toString()];
            blockIndex[item.value("Name").toString()] = nb++;
        }
        if (item.value("GUI").toString() == "Connector")
            linkIndex[item.value("Name").toString()] = nl++;
    }
    for (auto &item : out)
    {
        if (item.value("GUI").toString() == "Block Index") item = blockIndex;
        if (item.value("GUI").toString() == "Connector Index") item = linkIndex;
        if (item.value("GUI").toString() == "Graphic Widget") item["hasResults"] = false;
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
    {
        if (error) *error = QObject::tr("cannot write %1").arg(path);
        return false;
    }
    QDataStream o(&f);
    o.setVersion(QDataStream::Qt_4_5);
    o << (header.isEmpty() ? QString("GIFMod Data File version 1.3") : header) << out;
    return o.status() == QDataStream::Ok;
}

bool RestructureExperiments(const QString &source, const QString &path, const QStringList &experiments,
                            const QMap<QString, QString> &copyFrom, QString *error)
{
    QString header;
    Items items;
    if (!ReadRaw(source, &header, &items))
    {
        if (error) *error = QObject::tr("cannot read %1").arg(source);
        return false;
    }
    QStringList old;
    for (const auto &it : items)
        if (it.value("GUI").toString() == "Graphic Widget")
            old = it.value("Experiments").toStringList();
    if (old.isEmpty()) old << "experiment1";
    for (auto &it : items)
    {
        if (it.value("GUI").toString() == "Graphic Widget")
            it["Experiments"] = experiments;
        if (!it.contains("Properties")) continue;
        const PropEntries pe(it.value("Properties").toString());
        PropEntries out(QString{});
        // "All experiments" entries and those of experiments that stay.
        for (const auto &[x, n, r] : pe.e)
            if (x == "All experiments" || x == "Global" || experiments.contains(x))
                out.e.append({x, n, r});
        // New experiments start as a copy of another (GIFMod's "copy from
        // current experiment"), or of the first experiment of the source.
        for (const QString &x : experiments)
        {
            if (old.contains(x)) continue;
            const QString from = copyFrom.value(x, old.first());
            for (const auto &[y, n, r] : pe.e)
                if (y == from) out.set(x, n, r);
            // Values only held for all experiments are copied too.
            for (const auto &[y, n, r] : pe.e)
                if (y == "All experiments" || y == "Global")
                {
                    bool have = false;
                    for (const auto &[z, m, q] : out.e) if (z == x && m == n) have = true;
                    if (!have) out.set(x, n, r);
                }
        }
        it["Properties"] = out.compact();
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
    {
        if (error) *error = QObject::tr("cannot write %1").arg(path);
        return false;
    }
    QDataStream o(&f);
    o.setVersion(QDataStream::Qt_4_5);
    o << (header.isEmpty() ? QString("GIFMod Data File version 1.3") : header) << items;
    return o.status() == QDataStream::Ok;
}

} // namespace legacy
