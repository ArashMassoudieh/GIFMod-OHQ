#include "gifmodui.h"

#include "System.h"
#include "gexpr.h"
#include "legacy.h"
#include "experiments.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>

#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

using std::string;

namespace gifmodui {

namespace {

const char *kBlockTypes[] = {"Soil", "Pond", "Storage", "Catchment", "Darcy", "Stream"};

// Parameters a connector inherits from its blocks when left at 0
// (flow_params slotNames 0-7 share names with the block's soil parameters).
const char *kInherited[] = {"ks", "theta_s", "theta_r", "vg_alpha", "vg_n", "vg_m",
                            "lambda", "storativity"};

bool IsSoilish(const QString &t) { return t == "Soil" || t == "Darcy" || t == "Storage"; }
bool IsSurface(const QString &t) { return t == "Pond" || t == "Stream"; }

string Num(double v)
{
    std::ostringstream os;
    os.precision(12);
    os << v;
    return os.str();
}

double Val(Object *o, const string &q)
{
    if (!o || !o->HasQuantity(q))
        return 0;
    return o->GetVal(q, Expression::timing::present);
}

void Set(Object *o, const string &q, double v)
{
    if (!o->HasQuantity(q))
        return;
    o->SetProperty(q, Num(v), true, false);
    o->SetVal(q, v);
}

// Replaces a link's quantity set with that of another type, keeping every
// value the two types share.
bool Retype(System *sys, Link *l, const string &type)
{
    std::map<string, string> keep;
    QuanSet *vars = l->GetVars();
    for (auto it = vars->const_begin(); it != vars->const_end(); ++it)
    {
        keep[it->first] = l->Variable(it->first)->GetProperty();
    }
    if (!l->SetQuantities(sys, type))
        return false;
    for (const auto &kv : keep)
    {
        // Quantities that are expressions in the new type (e.g. area of a
        // variable-area "_va" connector) keep the new type's expression.
        if (!l->HasQuantity(kv.first) || kv.first == "flow" || kv.first == "gifmod_formula")
            continue;
        if (l->Variable(kv.first)->GetType() == Quan::_type::expression)
            continue;
        l->SetProperty(kv.first, kv.second, true, false);
    }
    return true;
}

bool IsPairType(const string &t)
{
    static const QRegularExpression re(
        "^GIFMod_(Soil|Pond|Storage|Catchment|Darcy|Stream)_(Soil|Pond|Storage|Catchment|Darcy|Stream)(_up)?(_va)?$");
    return re.match(QString::fromStdString(t)).hasMatch();
}

// ---------------------------------------------------------------------------
// GIFMod formulas (gifmod_formula), user expressions in GIFMod syntax and
// GIFMod's smoothed lookup tables (_frs), turned into OHQ expressions from the
// values the objects have now, so a model stays editable in the app.

// fs_params / flow_params slot -> quantity name (gen_components.py)
const std::map<int, string> kBlockSlots = {
    {0, "ks"}, {1, "theta_s"}, {2, "theta_r"}, {3, "vg_alpha"}, {4, "vg_n"}, {5, "vg_m"},
    {6, "lambda"}, {7, "storativity"}, {12, "depression_storage"}, {15, "storage_epsilon"},
    {16, "storage_n"}};
const std::map<int, string> kLinkSlots = {
    {0, "ks"}, {1, "theta_s"}, {2, "theta_r"}, {3, "vg_alpha"}, {4, "vg_n"}, {5, "vg_m"},
    {6, "lambda"}, {7, "storativity"}, {8, "flow_exponent"}, {10, "z1"}, {11, "z2"},
    {12, "rating_curve_coeff"}, {13, "rating_curve_power"}, {14, "rating_curve_datum"},
    {17, "pipe_c"}, {35, "width"}};

string StringProp(Object *o, const string &q)
{
    if (!o->HasQuantity(q))
        return string();
    return QString::fromStdString(o->Variable(q)->GetProperty()).trimmed().toStdString();
}

string BlockCode(int c)
{
    static const std::map<int, string> names = {
        {1, "head"}, {2, "area"}, {3, "volume"}, {4, "Storage"}, {5, "bottom_elevation"},
        {9, "Se"}, {10, "theta"}, {13, "vapor_diffusion"}, {14, "bulk_density"}};
    auto it = names.find(c);
    if (it != names.end()) return it->second;
    if (c == 6) return "(volume/area)";
    if (c == 7 || c == 12) return "0";
    if (c >= 50 && c < 100 && kBlockSlots.count(c - 50)) return kBlockSlots.at(c - 50);
    throw gexpr::Unsupported("block code f[" + std::to_string(c) + "]");
}

// CMBBlock::get_val for codes inside lookup tables; se < -1e9 means "use the block's own".
double BlockValue(Object *b, int code, double se)
{
    switch (code) {
    case 2: return Val(b, "area");
    case 3: return Val(b, "volume");
    case 4: return Val(b, "Storage");
    case 5: return Val(b, "bottom_elevation");
    case 6: return Val(b, "area") != 0 ? Val(b, "volume") / Val(b, "area") : 0;
    case 9: return se;
    case 10: return se * (Val(b, "theta_s") - Val(b, "theta_r")) + Val(b, "theta_r");
    case 13: return Val(b, "vapor_diffusion");
    case 14: return Val(b, "bulk_density");
    }
    if (code >= 50 && code < 100 && kBlockSlots.count(code - 50))
        return Val(b, kBlockSlots.at(code - 50));
    throw gexpr::Unsupported("block code " + std::to_string(code) + " in a lookup table");
}

bool UseTables(Object *o)
{
    return StringProp(o, "retention_curve") != "Exact formula";
}

// When set (by ExportOhq), records every expression PrepareForRun assigns,
// keyed by object name, so the export can turn them into model-specific types.
std::map<string, std::map<string, string>> *g_exprLog = nullptr;

bool SetExpressionOf(Object *o, const string &q, const string &expr)
{
    Quan *v = o->Variable(q);
    if (!v) return false;
    if (g_exprLog) (*g_exprLog)[o->GetName()][q] = expr;
    v->SetType(Quan::_type::expression);
    return v->SetExpression(expr);
}

// Returns a note when the object got a GIFMod-derived expression or failed to.
QString ApplyBlockFormula(Object *b)
{
    if (!b->HasQuantity("gifmod_formula") || !b->HasQuantity("head"))
        return QString();
    const string user = StringProp(b, "h_s_expression");
    const string formula = user.empty() ? StringProp(b, "gifmod_formula") : user;
    const bool tables = UseTables(b) && formula.find("_frs") != string::npos;
    if (user.empty() && !tables)
        return QString();   // the type's own head expression is already right
    try
    {
        gexpr::Emitter::FrsHandler frs;
        if (tables)
            frs = [b](const gexpr::Term &inner) {
                auto f = [&](double se, double z0) {
                    return gexpr::eval(inner, [&](char, int c) {
                        return c == 5 ? z0 : BlockValue(b, c, se);
                    }, true);
                };
                std::vector<double> xs, y0, y1, y;
                gexpr::smoothedTable([&](double se) { return f(se, 0.0); }, 1e-16, 2.0, xs, y0);
                gexpr::smoothedTable([&](double se) { return f(se, 1.0); }, 1e-16, 2.0, xs, y1);
                bool additive = y0.size() == y1.size();
                for (size_t i = 0; additive && i < y0.size(); i++)
                    additive = std::fabs(y0[i] + 1 - y1[i]) < 1e-9;
                if (additive)
                    return "(bottom_elevation+" + gexpr::rampExpression("Se", xs, y0) + ")";
                gexpr::smoothedTable([&](double se) { return f(se, Val(b, "bottom_elevation")); }, 1e-16, 2.0, xs, y);
                return gexpr::rampExpression("Se", xs, y);
            };
        gexpr::Emitter em([](char, const string &x) { return BlockCode(std::atoi(x.c_str())); }, true, frs);
        const string head = em.translate(*gexpr::parse(formula));
        if (!SetExpressionOf(b, "head", head))
            return QString("%1: could not use head expression").arg(QString::fromStdString(b->GetName()));
        return user.empty() ? QString() : QString("%1: user head expression %2").arg(QString::fromStdString(b->GetName()), QString::fromStdString(user));
    }
    catch (const std::exception &e)
    {
        return QString("%1: %2").arg(QString::fromStdString(b->GetName()), e.what());
    }
}

QString ApplyLinkFormula(Link *l, Object *src, Object *dst)
{
    if (!l->HasQuantity("gifmod_formula"))
        return QString();
    const string user = StringProp(l, "flow_expression");
    const string userArea = StringProp(l, "area_expression");
    const string formula = user.empty() ? StringProp(l, "gifmod_formula") : user;
    const bool tables = UseTables(l) && formula.find("_frs") != string::npos;
    if (user.empty() && userArea.empty() && !tables)
        return QString();
    std::map<int, string> slotNames = kLinkSlots;
    if (formula.find("f[85]") != string::npos || formula.find("f[58]") != string::npos)
        slotNames[6] = "n_manning";
    if (l->HasQuantity("diameter"))
        slotNames[2] = "diameter";
    auto mapper = [&](char kind, const string &x) -> string {
        const int c = std::atoi(x.c_str());
        if (kind == 's' || kind == 'e')
        {
            const string b = BlockCode(c);
            if (b == "0") return "0";
            if (b[0] == '(') return string("(volume.") + kind + "/area." + kind + ")";
            return b + "." + kind;
        }
        if (c == 2) return "area";
        if (c == 6) return "length";
        if (c == 9) return "Se";
        if (c >= 50 && c < 100 && slotNames.count(c - 50) && l->HasQuantity(slotNames.at(c - 50)))
            return slotNames.at(c - 50);
        throw gexpr::Unsupported("connector code f[" + std::to_string(c) + "]");
    };
    try
    {
        gexpr::Emitter::FrsHandler frs;
        if (tables)
            frs = [&](const gexpr::Term &inner) {
                std::vector<double> xs, ys;
                gexpr::smoothedTable([&](double se) {
                    return gexpr::eval(inner, [&](char kind, int c) -> double {
                        if (kind == 'f')
                        {
                            if (c == 9) return se;
                            if (c == 2) return Val(l, "area");
                            if (c == 6) return Val(l, "length");
                            if (c >= 50 && c < 100 && slotNames.count(c - 50)) return Val(l, slotNames.at(c - 50));
                            throw gexpr::Unsupported("connector code " + std::to_string(c) + " in a lookup table");
                        }
                        return BlockValue(kind == 's' ? src : dst, c, se);
                    }, false);
                }, -0.3, 1.3, xs, ys);
                return gexpr::rampExpression("Se", xs, ys);
            };
        if (!user.empty() || tables)
        {
            const string flow = gexpr::Emitter(mapper, false, frs).translate(*gexpr::parse(formula));
            if (!SetExpressionOf(l, "flow", flow))
                return QString("%1: could not use flow expression").arg(QString::fromStdString(l->GetName()));
        }
        if (!userArea.empty())
        {
            const string area = gexpr::Emitter(mapper, false).translate(*gexpr::parse(userArea));
            if (!SetExpressionOf(l, "area", area))
                return QString("%1: could not use area expression").arg(QString::fromStdString(l->GetName()));
        }
        if (!user.empty() || !userArea.empty())
            return QString("%1: user expression").arg(QString::fromStdString(l->GetName()));
        return QString();
    }
    catch (const std::exception &e)
    {
        return QString("%1: %2").arg(QString::fromStdString(l->GetName()), e.what());
    }
}

} // namespace

QString BaseBlockType(const string &ohqType)
{
    static const QRegularExpression re("^GIFMod_([A-Za-z]+?)(_(table|custom)_\\d+)?$");
    const auto m = re.match(QString::fromStdString(ohqType));
    if (!m.hasMatch())
        return QString();
    for (const char *b : kBlockTypes)
        if (m.captured(1) == b)
            return m.captured(1);
    return QString();
}

bool IsGIFModBlockType(const string &t)
{
    for (const char *b : kBlockTypes)
        if (t == string("GIFMod_") + b)
            return true;
    return false;
}

bool IsGIFModSourceType(const string &t)
{
    return t.rfind("GIFMod_ET_", 0) == 0 || t == "Precipitation";
}

QString ResolveConnectorType(System *sys, const string &src, const string &dst,
                             bool constantArea, QString *why)
{
    Block *a = sys->block(src);
    Block *b = sys->block(dst);
    const QString ta = a ? BaseBlockType(a->GetType()) : QString();
    const QString tb = b ? BaseBlockType(b->GetType()) : QString();
    if (ta.isEmpty() || tb.isEmpty())
    {
        if (why)
            *why = QObject::tr("a GIFMod connector can only join GIFMod blocks");
        return QString();
    }
    const bool up = Val(a, "bottom_elevation") < Val(b, "bottom_elevation");
    const QString base = QString("GIFMod_%1_%2").arg(ta, tb);
    QStringList tries;
    // GIFMod: flow2 when the source sits lower; a variable-area version exists
    // only for pairs listed with 0 in const_area.
    const QString dir = base + (up ? "_up" : "");
    if (!constantArea)
        tries << dir + "_va";
    tries << dir;
    for (const QString &t : tries)
        if (sys->GetModel(t.toStdString()))
            return t;
    if (why)
        *why = up ? QObject::tr("GIFMod has no flow law from a lower %1 up to a %2").arg(ta, tb)
                  : QObject::tr("GIFMod has no flow law from %1 to %2").arg(ta, tb);
    return QString();
}

QString ImportLegacy(const QString &gifm, const QString &resourceDir, QStringList *notes,
                     QString *error, const QString &experiment)
{
    const QJsonObject model = legacy::ReadGifm(gifm, error);
    if (model.isEmpty())
        return QString();
    const QFileInfo fi(gifm);
    QDir dir(fi.absolutePath());
    const QString files = fi.completeBaseName() + "_files";
    if (!dir.exists(files) && !dir.mkdir(files))
    {
        if (error) *error = QObject::tr("cannot create folder %1 next to the model").arg(files);
        return QString();
    }
    legacy::ImportResult r;
    if (!legacy::ToScript(model, fi.absolutePath(), dir.absoluteFilePath(files), resourceDir, experiment, &r, error))
        return QString();
    if (notes)
    {
        *notes << QObject::tr("Imported GIFMod model '%1' (experiment '%2')").arg(fi.fileName(), r.experiment);
        for (const QString &w : r.warnings) *notes << QObject::tr("Import: %1").arg(w);
    }
    SetLegacySource(fi.absoluteFilePath(), r.experiment);
    QDir tmp(QDir::temp().absoluteFilePath("gifmod-import"));
    tmp.mkpath(".");
    const QString script = tmp.absoluteFilePath(fi.completeBaseName() + ".ohq");
    QFile f(script);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        if (error) *error = QObject::tr("cannot write %1").arg(script);
        return QString();
    }
    QTextStream(&f) << r.script;
    return script;
}

namespace {
QString g_legacySource, g_legacyExperiment;
}

void SetLegacySource(const QString &gifm, const QString &experiment)
{
    g_legacySource = gifm;
    g_legacyExperiment = experiment;
}

QString LegacySource() { return g_legacySource; }

bool SaveLegacy(System *sys, const QString &path, const QString &resourceDir,
                QStringList *notes, QString *error)
{
    // Every experiment is written in turn, each pass starting from the file the
    // previous one wrote. Temporary files sit next to the target (relative file
    // names in the model resolve from there) and replace it at the end.
    Experiments &ex = Experiments::instance();
    ex.Capture(sys);
    QStringList warnings, temps;
    auto cleanup = [&]() { for (const QString &t : temps) QFile::remove(t); };
    QString source = g_legacySource;
    if (!source.isEmpty() && !QFileInfo::exists(source)) source.clear();
    if (source.isEmpty()) source = QDir(resourceDir).absoluteFilePath("gifmod_template.GIFM");
    const bool fresh = g_legacySource.isEmpty() || !QFileInfo::exists(g_legacySource);

    QStringList sourceExps;
    {
        QString err;
        const QJsonObject m = legacy::ReadGifm(source, &err);
        for (const QJsonValue &v : m["items"].toArray())
            if (v.toObject()["GUI"].toString() == "Graphic Widget")
                for (const QJsonValue &e : v.toObject()["Experiments"].toArray()) sourceExps << e.toString();
        if (sourceExps.isEmpty()) sourceExps << "experiment1";
    }
    const QStringList names = ex.Names();
    if (names != sourceExps)
    {
        const QString t = path + ".experiments.saving";
        temps << t;
        if (!legacy::RestructureExperiments(source, t, names, ex.NewExperiments(), error))
        {
            cleanup();
            return false;
        }
        source = t;
    }
    for (int i = 0; i < names.size(); i++)
    {
        System copy(*sys);
        if (const Snapshot *v = ex.Values(names[i])) ApplySnapshot(&copy, *v);
        const QString t = path + QString(".%1.saving").arg(i);
        temps << t;
        // A model started in the app has no original: compare with GIFMod's defaults.
        const QString orig = (fresh && source.endsWith("gifmod_template.GIFM")) ? QString() : source;
        QStringList w;
        if (!legacy::WriteGifm(&copy, t, orig, resourceDir, names[i], &w, error))
        {
            cleanup();
            return false;
        }
        for (const QString &x : w)
            warnings << (names.size() > 1 ? names[i] + ": " + x : x);
        source = t;
    }
    QFile::remove(path);
    if (!QFile::copy(source, path))
    {
        if (error) *error = QObject::tr("cannot write %1").arg(path);
        cleanup();
        return false;
    }
    cleanup();
    warnings.removeDuplicates();
    if (notes) for (const QString &w : warnings) *notes << QObject::tr("Save: %1").arg(w);
    g_legacySource = QFileInfo(path).absoluteFilePath();
    g_legacyExperiment = names.first();
    ex.MarkSaved();
    return true;
}

// Two-argument _max/_min as (a+b+|a-b|)/2 and (a+b-|a-b|)/2 (no ';', which
// OHQ scripts split values on).
string NoSemicolon(string e)
{
    for (;;)
    {
        size_t at = string::npos;
        bool isMax = false;
        for (const char *f : {"_max(", "_min("})
        {
            const size_t k = e.rfind(f);
            if (k != string::npos && (at == string::npos || k > at)) { at = k; isMax = string(f) == "_max("; }
        }
        if (at == string::npos) return e;
        const size_t open = at + 4;
        int depth = 0;
        size_t semi = string::npos, close = string::npos;
        for (size_t i = open; i < e.size(); i++)
        {
            if (e[i] == '(') depth++;
            else if (e[i] == ')') { if (--depth == 0) { close = i; break; } }
            else if (e[i] == ';' && depth == 1 && semi == string::npos) semi = i;
        }
        if (close == string::npos || semi == string::npos) return e;
        const string a = e.substr(open + 1, semi - open - 1), b = e.substr(semi + 1, close - semi - 1);
        e = e.substr(0, at) + "(((" + a + ")+(" + b + ")" + (isMax ? "+" : "-") + "_abs((" + a + ")-(" + b + ")))/2)" + e.substr(close + 1);
    }
}

// GIFMod's sorption exchange and particle phase transfer as OHQ reactions
// (CMedium::getres_C/getres_Q), made on the copy that is solved from the
// parameters on the constituents, so that editing those takes effect.
void PrepareWaterQuality(System *sys, QStringList &notes)
{
    const string tiny = "0.0000000001";
    std::map<string, Constituent *> particle;          // GIFMod particle -> mobile phase
    std::map<string, std::map<string, string>> phaseOf; // particle -> phase -> OHQ name
    std::map<std::pair<string, string>, std::map<string, string>> boundTo;  // (constituent, particle) -> phase -> name
    for (unsigned int i = 0; i < sys->ConstituentsCount(); i++)
    {
        Constituent *c = sys->constituent(i);
        const string t = c->GetType(), p = StringProp(c, "gifmod_particle");
        if (t == "GIFMod_Particle_Mobile") { particle[p] = c; phaseOf[p]["mobile"] = c->GetName(); }
        if (t == "GIFMod_Particle_Attached") phaseOf[p][StringProp(c, "gifmod_phase")] = c->GetName();
        if (t == "GIFMod_Sorbed_Mobile_Particle") boundTo[{StringProp(c, "gifmod_of"), p}]["mobile"] = c->GetName();
        if (t == "GIFMod_Sorbed_Attached_Particle") boundTo[{StringProp(c, "gifmod_of"), p}][StringProp(c, "gifmod_phase")] = c->GetName();
    }
    // Phase compartments take the particle's own parameters.
    for (unsigned int i = 0; i < sys->ConstituentsCount(); i++)
    {
        Constituent *c = sys->constituent(i);
        const string t = c->GetType();
        if (t != "GIFMod_Particle_Attached" && t.rfind("GIFMod_Sorbed_", 0) != 0) continue;
        auto it = particle.find(StringProp(c, "gifmod_particle"));
        if (it == particle.end()) continue;
        for (const char *q : {"air_partitioning", "particle_bulk_density", "settling_velocity", "diffusion_coefficient", "particle_dispersivity"})
            if (c->HasQuantity(q)) Set(c, q, Val(it->second, q));
    }

    int n = 0;
    auto create = [&](const string &rate, const std::vector<std::pair<string, double>> &stoich) {
        // as Command::Execute does for "create reaction"
        const string name = "gifmod_exchange_" + std::to_string(++n);
        Reaction r;
        r.SetName(name);
        r.SetType("GIFMod_Exchange");
        sys->AddReaction(r);
        Reaction *x = sys->reaction(name);
        bool ok = x && x->SetProperty("rate_expression", NoSemicolon(rate), true, false);
        for (const auto &[c, v] : stoich)
            ok = ok && x->SetProperty(c + ":stoichiometric_constant", gexpr::exact(v), true, false);
        if (!ok)
            notes << QObject::tr("water quality: could not create the exchange %1").arg(QString::fromStdString(rate));
    };
    auto factorOf = [&](Constituent *c) -> string {
        const string e = StringProp(c, "exchange_rate_factor_expression");
        if (!e.empty())
        {
            try
            {
                gexpr::Emitter em([](char, const string &x) { return BlockCode(std::atoi(x.c_str())); }, true);
                return "(" + em.translate(*gexpr::parse(e)) + ")";
            }
            catch (const std::exception &ex)
            {
                notes << QObject::tr("%1: exchange rate factor %2 not translated (%3); 1 is used")
                             .arg(QString::fromStdString(c->GetName()), QString::fromStdString(e), ex.what());
            }
        }
        return gexpr::exact(Val(c, "exchange_rate_factor"));
    };
    auto mobileCap = [&](Constituent *c) {
        return "_max(Storage+" + gexpr::exact(Val(c, "air_partitioning")) + "*gifmod_air_content;" + tiny + ")";
    };
    auto attachedCap = [&](Constituent *c) {
        const double rho = Val(c, "particle_bulk_density");
        return "(" + (rho != 0 ? gexpr::exact(rho) : string("bulk_density")) + "*volume+" + tiny + ")";
    };

    // Sorption exchange: k * f * (kd * C - Cs) per unit capacity.
    for (unsigned int i = 0; i < sys->ConstituentsCount(); i++)
    {
        Constituent *c = sys->constituent(i);
        const string t = c->GetType();
        if (t.rfind("GIFMod_Sorbed", 0) != 0) continue;
        const double k = Val(c, "exchange_rate"), kd = Val(c, "partitioning_coefficient");
        Constituent *aq = sys->constituent(StringProp(c, "gifmod_of"));
        if (k == 0 || !aq) continue;
        const string f = factorOf(aq), C = aq->GetName(), S = c->GetName();
        if (t == "GIFMod_Sorbed")
            create(gexpr::exact(k) + "*" + f + "*(" + gexpr::exact(kd) + "*" + C + "-" + S + ")*(volume*bulk_density)",
                   {{C, -1}, {S, 1}});
        else
        {
            const string p = StringProp(c, "gifmod_particle");
            const string ph = t == "GIFMod_Sorbed_Mobile_Particle" ? "mobile" : StringProp(c, "gifmod_phase");
            if (!phaseOf[p].count(ph)) continue;
            const string G = phaseOf[p][ph];
            const string cap = ph == "mobile" ? mobileCap(c) : attachedCap(c);
            create(gexpr::exact(k) + "*" + f + "*(" + gexpr::exact(kd) + "*" + C + "*" + G + "-" + S + ")*" + cap,
                   {{C, -1}, {S, 1}});
        }
    }

    // Particle phase transfer, K[l][k] * G_l * V, for the particle and for
    // what is sorbed on it.
    for (const auto &[p, mob] : particle)
    {
        const int phases = int(Val(mob, "phases") + 0.5);
        if (phases < 2) continue;
        const double irr = Val(mob, "irrevcolfraction"), ssa = Val(mob, "specsurfarea"), ae = Val(mob, "attachmenteff"),
                     ce = Val(mob, "collectioneff"), gmax = Val(mob, "gmax"), rel = Val(mob, "releasecoeff"),
                     vc = Val(mob, "critvel");
        auto &ph = phaseOf[p];
        std::vector<std::tuple<string, string, string>> K;   // from, to, coefficient
        const string release = gexpr::exact(ssa * rel) + "*_pos(_abs(gifmod_velocity)-" + gexpr::exact(vc) + ")";
        if (gmax == 0 && ssa * ae * ce != 0)
            notes << QObject::tr("particle %1: saturation attachment concentration is 0; no attachment").arg(QString::fromStdString(p));
        if (phases == 2 && ph.count("attached"))
        {
            if (gmax != 0)
                K.push_back({"mobile", "attached", gexpr::exact(irr * ssa * ae * ce) + "*_abs(gifmod_velocity)*(" + gexpr::exact(gmax) + "-" + ph["attached"] + ")/" + gexpr::exact(gmax)});
            K.push_back({"attached", "mobile", release});
        }
        if (phases == 3 && ph.count("ir_attached") && ph.count("r_attached"))
        {
            const string room = "(" + gexpr::exact(gmax) + "-" + ph["ir_attached"] + "-" + ph["r_attached"] + ")/" + gexpr::exact(gmax);
            if (gmax != 0)
            {
                K.push_back({"mobile", "ir_attached", gexpr::exact(irr * ssa * ae * ce) + "*_abs(gifmod_velocity)*" + room});
                K.push_back({"mobile", "r_attached", gexpr::exact((1 - irr) * ssa * ae * ce) + "*_abs(gifmod_velocity)*" + room});
            }
            K.push_back({"r_attached", "mobile", release});
        }
        for (const auto &[from, to, coef] : K)
        {
            if (!ph.count(from) || !ph.count(to)) continue;
            create("(" + coef + ")*" + ph[from] + "*volume", {{ph[from], -1}, {ph[to], 1}});
            for (auto &[key, bound] : boundTo)
                if (key.second == p && bound.count(from) && bound.count(to))
                    create("(" + coef + ")*" + bound[from] + "*volume", {{bound[from], -1}, {bound[to], 1}});
        }
    }
}

// GIFMod's soil-moisture stress for transpiration and FAO-56 ET
// (Evaporation.cpp: _max(_min((f[10]-wp)/(fc-wp):1):0)). It depends on the
// receiving block, and OHQ evaluates only a source's coefficient in that
// block's context, so the stress goes into the coefficient with this
// source's wilting point and field capacity written in as numbers.
string Literal(double v)
{
    std::ostringstream os;
    os << std::fixed;
    os.precision(12);
    os << std::fabs(v);
    string t = os.str();
    while (!t.empty() && t.back() == '0') t.pop_back();
    if (!t.empty() && t.back() == '.') t.pop_back();
    if (t.empty()) t = "0";
    return v < 0 ? "(0-" + t + ")" : t;
}

void PrepareEvapotranspiration(System *sys, QStringList &notes)
{
    for (unsigned int i = 0; i < sys->SourcesCount(); i++)
    {
        Source *s = sys->source(i);
        const string t = s->GetType();
        string moisture;
        if (t == "GIFMod_ET_Transpiration_Moisture" || t == "GIFMod_ET_FAO_56")
            moisture = "et_moisture";
        else if (t == "GIFMod_ET_Transpiration_Suction")
            moisture = "head";
        else
            continue;
        const double wp = Val(s, "wilting_point");
        const double fc = Val(s, "field_capacity");
        if (fc == wp)
        {
            notes << QString("%1: field capacity equals wilting point, moisture stress left out")
                         .arg(QString::fromStdString(s->GetName()));
            continue;
        }
        const string expr = "area*_max(_min((" + moisture + "-" + Literal(wp) + ")*" + Literal(1.0 / (fc - wp))
                            + ";1);0)";
        if (!SetExpressionOf(s, "coefficient", expr))
            notes << QString("%1: could not set the moisture stress").arg(QString::fromStdString(s->GetName()));
    }
}

QStringList PrepareForRun(System *sys)
{
    QStringList notes;
    // Calibration parameters first: connector values are filled from the
    // blocks' (possibly parameter-driven) values below.
    if (sys->ParametersCount() > 0) sys->ApplyParameters();
    for (unsigned int i = 0; i < sys->BlockCount(); i++)
    {
        const QString n = ApplyBlockFormula(sys->block(i));
        if (!n.isEmpty()) notes << n;
    }
    for (unsigned int i = 0; i < sys->LinksCount(); i++)
    {
        Link *l = sys->link(i);
        if (l->s_Block_No() >= sys->BlockCount() || l->e_Block_No() >= sys->BlockCount())
            continue;
        Block *a = sys->block(l->s_Block_No());
        Block *b = sys->block(l->e_Block_No());
        if (!IsPairType(l->GetType()))
        {   // Darcy, pipe, normal-flow, rating-curve and user connectors
            const QString n = ApplyLinkFormula(l, a, b);
            if (!n.isEmpty()) notes << n;
            continue;
        }
        const QString ta = BaseBlockType(a->GetType());
        const QString tb = BaseBlockType(b->GetType());

        // 1. Flow direction and area kind.
        const bool isVa = QString::fromStdString(l->GetType()).endsWith("_va");
        const bool constantArea = !isVa && Val(l, "area") != 0;
        QString why;
        const QString t = ResolveConnectorType(sys, a->GetName(), b->GetName(), constantArea, &why);
        if (t.isEmpty())
            notes << QString("%1: %2").arg(QString::fromStdString(l->GetName()), why);
        else if (t.toStdString() != l->GetType())
        {
            if (Retype(sys, l, t.toStdString()))
                notes << QString("%1: uses %2").arg(QString::fromStdString(l->GetName()), t);
        }

        // 2. Parameters left at 0 come from the blocks (Medium.cpp ~2390).
        for (const char *p : kInherited)
        {
            if (!l->HasQuantity(p) || Val(l, p) != 0)
                continue;
            double v = 0;
            if (IsSoilish(ta) && IsSurface(tb))
                v = Val(a, p);
            if (IsSoilish(tb) && IsSurface(ta))
                v = Val(b, p);
            if (ta == tb)
                v = 0.5 * (Val(a, p) + Val(b, p));
            else if (ta == "Soil")
                v = Val(a, p);
            else if (tb == "Soil")
                v = Val(b, p);
            if (v != 0)
                Set(l, p, v);
        }
        if (ta == "Catchment" && tb == "Catchment" && l->HasQuantity("storativity") && Val(l, "storativity") == 0)
            Set(l, "storativity", 0.667);

        // 3. Area and length.
        const bool fixedArea = !QString::fromStdString(l->GetType()).endsWith("_va");
        if (fixedArea && Val(l, "area") == 0)
        {
            double A = 0;
            if (ta == tb) A = 0.5 * (Val(a, "area") + Val(b, "area"));
            else if (ta == "Soil") A = Val(a, "area");
            else if (tb == "Soil") A = Val(b, "area");
            if (A != 0) Set(l, "area", A);
        }
        if (Val(l, "length") == 0)
        {
            double d = 0;
            if (ta == tb) d = std::fabs(Val(a, "bottom_elevation") - Val(b, "bottom_elevation"));
            else if (ta == "Soil" && Val(a, "area") != 0) d = Val(a, "volume") / Val(a, "area") / 2;
            else if (tb == "Soil" && Val(b, "area") != 0) d = Val(b, "volume") / Val(b, "area") / 2;
            if (d != 0) Set(l, "length", d);
        }

        // 4. GIFMod formulas: user expressions and lookup tables.
        const QString n = ApplyLinkFormula(l, a, b);
        if (!n.isEmpty()) notes << n;
    }
    PrepareEvapotranspiration(sys, notes);
    PrepareWaterQuality(sys, notes);
    return notes;
}

} // namespace gifmodui


// ---------------------------------------------------------------------------
// Export to a plain OpenHydroQual model.
//
// The model is prepared exactly as for a run (connector types, inherited
// values, GIFMod lookup tables, user expressions). Expressions that differ per
// object become model-specific types in <name>_gifmod_types.json; that file and
// gifmod_components.json are written next to the .ohq so stock OpenHydroQual
// can open it.
bool gifmodui::ExportOhq(System *sys, const QString &path, const QString &resourceDir,
               QStringList *notes, QString *error)
{
    System copy(*sys);
    std::map<string, std::map<string, string>> log;
    g_exprLog = &log;
    const QStringList prep = PrepareForRun(&copy);
    g_exprLog = nullptr;
    if (notes) *notes << prep;

    const QFileInfo out(path);
    const QDir dir = out.absoluteDir();
    QDir().mkpath(dir.absolutePath());
    const QString compsSrc = resourceDir + "/gifmod_components.json";
    const QString compsDst = dir.absoluteFilePath("gifmod_components.json");
    QFile cf(compsSrc);
    if (!cf.open(QIODevice::ReadOnly))
    {
        if (error) *error = "Cannot read " + compsSrc;
        return false;
    }
    const QByteArray compsBytes = cf.readAll();
    cf.close();
    const QJsonObject comps = QJsonDocument::fromJson(compsBytes).object();
    if (QFileInfo(compsSrc).canonicalFilePath() != QFileInfo(compsDst).canonicalFilePath())
    {
        QFile df(compsDst);
        if (!df.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            if (error) *error = "Cannot write " + compsDst;
            return false;
        }
        df.write(compsBytes);
    }

    // One type per distinct (base type, expressions) combination.
    QJsonObject custom;
    std::map<string, string> typeKeyToName, objectType;
    for (const auto &entry : log)
    {
        Object *o = copy.object(entry.first);
        if (!o) continue;
        const string base = o->GetType();
        if (!comps.contains(QString::fromStdString(base))) continue;
        string key = base;
        for (const auto &qe : entry.second) key += "\n" + qe.first + "=" + qe.second;
        auto it = typeKeyToName.find(key);
        if (it == typeKeyToName.end())
        {
            const string name = base + "_m" + std::to_string(typeKeyToName.size() + 1);
            QJsonObject t = comps.value(QString::fromStdString(base)).toObject();
            for (const auto &qe : entry.second)
            {
                const QString q = QString::fromStdString(qe.first);
                QJsonObject qo = t.value(q).toObject();
                qo["type"] = "expression";
                qo["expression"] = QString::fromStdString(qe.second);
                t[q] = qo;
            }
            t["description"] = t.value("description").toString() + " (GIFMod, model-specific)";
            t["typecategory"] = "Model-specific";
            custom[QString::fromStdString(name)] = t;
            it = typeKeyToName.emplace(key, name).first;
        }
        objectType[entry.first] = it->second;
    }

    std::vector<string> added = copy.addedtemplates;
    for (auto &a : added)
        if (QFileInfo(QString::fromStdString(a)).fileName() == "gifmod_components.json")
            a = compsDst.toStdString();
    if (std::find(added.begin(), added.end(), compsDst.toStdString()) == added.end())
        added.push_back(compsDst.toStdString());
    if (!custom.isEmpty())
    {
        const QString typesPath = dir.absoluteFilePath(out.completeBaseName() + "_gifmod_types.json");
        QFile tf(typesPath);
        if (!tf.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            if (error) *error = "Cannot write " + typesPath;
            return false;
        }
        tf.write(QJsonDocument(custom).toJson(QJsonDocument::Indented));
        tf.close();
        added.push_back(typesPath.toStdString());
    }

    const string tmp = (path + ".tmp").toStdString();
    if (!copy.SavetoScriptFile(tmp, "main_components.json", added))
    {
        if (error) *error = "Cannot write " + path;
        return false;
    }
    // Point objects at their model-specific types.
    QFile sf(QString::fromStdString(tmp));
    sf.open(QIODevice::ReadOnly);
    QStringList lines = QString::fromUtf8(sf.readAll()).split('\n');
    sf.close();
    QFile::remove(QString::fromStdString(tmp));
    static const QRegularExpression nameRe("(?:^|[;,])\\s*name\\s*=\\s*([^,;]+)");
    static const QRegularExpression typeRe("([;,]\\s*type\\s*=\\s*)([^,;]+)");
    // Data files the script names relative to the model's folder (the series
    // the importer converts, e.g. gifmod_*.csv) are copied next to the export.
    const QDir modelDir(QString::fromStdString(sys->GetWorkingFolder()));
    static const QRegularExpression valueRe("[;,]\\s*[A-Za-z_][A-Za-z0-9_:]*\\s*=\\s*([^,;]+)");
    for (const QString &line : lines)
    {
        if (!line.startsWith("create ")) continue;
        for (auto it = valueRe.globalMatch(line); it.hasNext();)
        {
            const QString v = it.next().captured(1).trimmed();
            if (QDir::isAbsolutePath(v) || !v.contains('.')) continue;
            const QString from = modelDir.absoluteFilePath(v), to = dir.absoluteFilePath(v);
            if (QFileInfo(from).isFile() && !QFileInfo::exists(to) && from != to)
                QFile::copy(from, to);
        }
    }
    for (QString &line : lines)
    {
        if (!line.startsWith("create block;") && !line.startsWith("create link;")
            && !line.startsWith("create source;")) continue;
        const auto m = nameRe.match(line);
        if (!m.hasMatch()) continue;
        auto ot = objectType.find(m.captured(1).trimmed().toStdString());
        if (ot == objectType.end()) continue;
        line.replace(typeRe, "\\1" + QString::fromStdString(ot->second));
    }
    QFile of(path);
    if (!of.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        if (error) *error = "Cannot write " + path;
        return false;
    }
    of.write(lines.join('\n').toUtf8());
    return true;
}

bool gifmodui::ExportOhqExperiments(System *sys, const QString &path, const QString &resourceDir,
                                    QStringList *notes, QString *error, QStringList *written)
{
    Experiments &ex = Experiments::instance();
    ex.Capture(sys);
    const QStringList names = ex.Names();
    if (names.size() < 2)
    {
        if (written) *written << path;
        return ExportOhq(sys, path, resourceDir, notes, error);
    }
    // OpenHydroQual has no experiments: one model per experiment.
    const QFileInfo fi(path);
    for (const QString &e : names)
    {
        System copy(*sys);
        if (const Snapshot *v = ex.Values(e)) ApplySnapshot(&copy, *v);
        const QString p = fi.absoluteDir().absoluteFilePath(fi.completeBaseName() + "_" + e + ".ohq");
        if (!ExportOhq(&copy, p, resourceDir, notes, error)) return false;
        if (written) *written << p;
    }
    return true;
}

