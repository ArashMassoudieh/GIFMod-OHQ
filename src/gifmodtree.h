// GIFMod's Project Explorer layout for OpenHydroQual's object tree.
#pragma once
class QTreeWidget;
namespace gifmodui {
// Regroups the category items OpenHydroQual put at the top level into
// GIFMod's order: Settings, Blocks, Connectors, Evapotranspirations,
// Water quality, Inverse modeling. Category items keep their text and
// roles, so their context menus and selection still work.
void ArrangeTree(QTreeWidget *tree);
}
