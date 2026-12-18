// Checks the C++ port of gexpr against the Python reference (cases.json).
#include "gexpr.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <cstdio>
#include <QRegularExpression>

// Same text apart from the last digits of numbers (floating-point rounding).
static bool sameNumbersText(const QString &a, const QString &b)
{
    static const QRegularExpression num("[0-9]+\\.?[0-9]*");
    QString sa = a, sb = b;
    if (QString(sa).replace(num, "#") != QString(sb).replace(num, "#")) return false;
    auto ia = num.globalMatch(a), ib = num.globalMatch(b);
    while (ia.hasNext() && ib.hasNext()) {
        const double x = ia.next().captured().toDouble(), y = ib.next().captured().toDouble();
        if (std::fabs(x - y) > 1e-9 * std::max(1.0, std::fabs(y))) return false;
    }
    return true;
}
int main(int argc, char **argv)
{
    QFile f(argc > 1 ? argv[1] : "cases.json");
    f.open(QIODevice::ReadOnly);
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    int ok = 0, bad = 0;
    for (const QJsonValue &v : root["cases"].toArray())
    {
        const QJsonObject c = v.toObject();
        const std::string expr = c["expr"].toString().toStdString();
        const bool block = c["block"].toBool();
        std::string em;
        gexpr::TermPtr t;
        try {
            t = gexpr::parse(expr);
            em = gexpr::Emitter([](char k, const std::string &x) { return std::string("K") + k + x; }, block).translate(*t);
        } catch (const std::exception &) { em = "UNSUPPORTED"; }
        bool good = em == c["emitted"].toString().toStdString();
        if (!c["value"].isNull() && t)
        {
            double val = gexpr::eval(*t, [](char k, int x) { return 0.3 + 0.01 * (x % 37) + (k == 's' ? 0.2 : 0.0); }, block);
            const double ref = c["value"].toDouble();
            good = good && std::fabs(val - ref) <= 1e-9 * std::max(1.0, std::fabs(ref));
        }
        if (good) ok++;
        else if (++bad <= 5) std::printf("MISMATCH %s (%s)\n  cpp: %s\n  py:  %s\n", expr.c_str(), block ? "block" : "link", em.c_str(), c["emitted"].toString().toStdString().c_str());
    }
    std::vector<double> xs, ys;
    gexpr::smoothedTable([](double s) { return std::sin(3 * s) + s * s; }, 1e-16, 2.0, xs, ys);
    const bool rampOk = sameNumbersText(QString::fromStdString(gexpr::rampExpression("Se", xs, ys)), root["ramp"].toString());
    int exOk = 0;
    for (const QJsonValue &e : root["exact"].toArray())
        exOk += gexpr::exact(e.toArray()[0].toDouble()) == e.toArray()[1].toString().toStdString();
    std::printf("%d formulas match, %d differ; ramp %s; exact %d/%d\n", ok, bad, rampOk ? "matches" : "DIFFERS", exOk, int(root["exact"].toArray().size()));
    return bad || !rampOk ? 1 : 0;
}
