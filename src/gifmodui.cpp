#include "gifmodui.h"

#include "System.h"

#include <QRegularExpression>
#include <cmath>
#include <map>
#include <sstream>

using std::string;

namespace gifmodui {

namespace {

const char *kBlockTypes[] = {"Soil", "Pond", "Storage", "Catchment", "Darcy", "Stream"};

// Parameters a connector inherits from its blocks when left at 0
// (flow_params slots 0-7 share names with the block's soil parameters).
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
        Quan q = it->second;
        keep[it->first] = q.GetProperty();
    }
    if (!l->SetQuantities(sys, type))
        return false;
    for (const auto &kv : keep)
        if (l->HasQuantity(kv.first) && kv.first != "flow" && kv.first != "area_expression")
            l->SetProperty(kv.first, kv.second, true, false);
    return true;
}

bool IsPairType(const string &t)
{
    static const QRegularExpression re(
        "^GIFMod_(Soil|Pond|Storage|Catchment|Darcy|Stream)_(Soil|Pond|Storage|Catchment|Darcy|Stream)(_up)?(_va)?$");
    return re.match(QString::fromStdString(t)).hasMatch();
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

QStringList PrepareForRun(System *sys)
{
    QStringList notes;
    for (unsigned int i = 0; i < sys->LinksCount(); i++)
    {
        Link *l = sys->link(i);
        if (!IsPairType(l->GetType()))
            continue;
        if (l->s_Block_No() >= sys->BlockCount() || l->e_Block_No() >= sys->BlockCount())
            continue;
        Block *a = sys->block(l->s_Block_No());
        Block *b = sys->block(l->e_Block_No());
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
    }
    return notes;
}

} // namespace gifmodui
