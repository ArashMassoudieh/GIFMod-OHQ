// gfm2json: reads a legacy GIFMod model file (.GIFM) without any GIFMod classes
// and writes its contents as JSON. Format: QDataStream (Qt_4_5) containing a
// header QString followed by QList<QMap<QString, QVariant>>.
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariant>
#include <cstdio>

static QJsonValue toJson(const QVariant &v)
{
    switch (v.typeId()) {
    case QMetaType::QVariantMap: {
        QJsonObject o; const QVariantMap m = v.toMap();
        for (auto it = m.begin(); it != m.end(); ++it) o.insert(it.key(), toJson(it.value()));
        return o;
    }
    case QMetaType::QVariantList: {
        QJsonArray a; for (const QVariant &x : v.toList()) a.append(toJson(x)); return a;
    }
    case QMetaType::QStringList: return QJsonArray::fromStringList(v.toStringList());
    case QMetaType::Bool: return v.toBool();
    case QMetaType::Int: case QMetaType::UInt: case QMetaType::LongLong: case QMetaType::ULongLong:
        return v.toLongLong();
    case QMetaType::Double: case QMetaType::Float: return v.toDouble();
    case QMetaType::QString: return v.toString();
    default:
        if (v.canConvert<QString>()) return QJsonObject{{"_type", QString(v.typeName())}, {"value", v.toString()}};
        return QJsonObject{{"_type", QString(v.typeName())}, {"value", QJsonValue()}};
    }
}

// Decodes PropList::compact(): "experiment$$$property$$$value###..." where value may be
// an XString::compact() "%compacted%value;unit;unitsList...;defaultUnit;".
static QJsonObject decodeProperties(const QString &c)
{
    QJsonObject byExperiment;
    if (c.isEmpty()) return byExperiment;
    QString text = c; text.replace("Global", "All experiments");
    for (const QString &entry : text.split("###")) {
        QStringList parts = entry.split("$$$");
        if (parts.size() < 3) continue;
        QString experiment = parts[0], name = parts[1], raw = parts.mid(2).join("$$$");
        if (name == "Interface / cross sectional area") name = "Interface/cross sectional area";
        if (name == "Saturated hydraulic conductivity") name = "Saturated hydraulic conductivity (ks)";
        QJsonObject val;
        if (raw.contains("%compacted%")) {
            QStringList f; for (const QString &x : QString(raw).remove("%compacted%").split(";")) if (!x.trimmed().isEmpty()) f << x;
            val["value"] = f.value(0);
            if (f.size() > 1) val["unit"] = f[1];
            if (f.size() > 2) val["defaultUnit"] = f.last();
        } else val["value"] = raw;
        QJsonObject e = byExperiment.value(experiment).toObject();
        e[name] = val;
        byExperiment[experiment] = e;
    }
    return byExperiment;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc < 2) { fprintf(stderr, "usage: gfm2json model.GIFM [out.json]\n"); return 2; }
    QFile f(QString::fromLocal8Bit(argv[1]));
    if (!f.open(QIODevice::ReadOnly)) { fprintf(stderr, "cannot open %s\n", argv[1]); return 3; }
    QDataStream in(&f);
    in.setVersion(QDataStream::Qt_4_5);
    QString header; in >> header;
    QList<QMap<QString, QVariant>> items; in >> items;
    if (in.status() != QDataStream::Ok) { fprintf(stderr, "stream error %d\n", int(in.status())); return 4; }
    QJsonArray arr;
    for (const auto &m : items) {
        QJsonObject o;
        for (auto it = m.begin(); it != m.end(); ++it)
            o.insert(it.key(), it.key() == "Properties" ? QJsonValue(decodeProperties(it.value().toString())) : toJson(it.value()));
        arr.append(o);
    }
    QJsonObject root{{"header", header}, {"items", arr}};
    QByteArray out = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (argc > 2) { QFile o(QString::fromLocal8Bit(argv[2])); o.open(QIODevice::WriteOnly); o.write(out); }
    else fwrite(out.constData(), 1, out.size(), stdout);
    fprintf(stderr, "%s: %lld items\n", qPrintable(header), (long long)items.size());
    return 0;
}
