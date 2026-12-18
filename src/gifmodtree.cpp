#include "gifmodtree.h"

#include <QTreeWidget>
#include <QTreeWidgetItem>

namespace gifmodui {

void ArrangeTree(QTreeWidget *tree)
{
    auto take = [tree](const QString &text) -> QTreeWidgetItem * {
        for (int i = 0; i < tree->topLevelItemCount(); i++)
            if (tree->topLevelItem(i)->text(0) == text)
                return tree->takeTopLevelItem(i);
        return nullptr;
    };
    auto group = [](const QString &text, const QList<QTreeWidgetItem *> &children) {
        auto *g = new QTreeWidgetItem();
        g->setText(0, text);
        g->setData(0, Qt::UserRole, "group");   // not "main": no add/remove menu
        for (QTreeWidgetItem *c : children)
            if (c) g->addChild(c);
        return g;
    };

    QTreeWidgetItem *settings = take("Settings");
    QTreeWidgetItem *blocks = take("Blocks");
    QTreeWidgetItem *connectors = take("Connectors");
    QTreeWidgetItem *et = take("Evapotranspiration");
    QTreeWidgetItem *sources = take("Sources");
    QTreeWidgetItem *wq = group(QObject::tr("Water quality"),
                                {take("Constituents"), take("Reactions"), take("Reaction Parameters")});
    QTreeWidgetItem *inverse = group(QObject::tr("Inverse modeling"),
                                     {take("Parameters"), take("Observations"), take("Objective Functions")});
    // Model-specific types are an import detail; GIFMod users never see them.
    delete take("Model-specific");

    // GIFMod's names; the rain source ("Sources") is listed under Settings,
    // where GIFMod keeps its climate settings.
    if (et) et->setText(0, QObject::tr("Evapotranspirations"));
    if (settings && sources) settings->addChild(sources);

    QList<QTreeWidgetItem *> order;
    for (QTreeWidgetItem *it : {settings, blocks, connectors, et, wq, inverse})
        if (it) order << it;
    // Anything else OpenHydroQual adds goes after GIFMod's groups.
    while (tree->topLevelItemCount() > 0)
        order << tree->takeTopLevelItem(0);
    tree->addTopLevelItems(order);
}

}
