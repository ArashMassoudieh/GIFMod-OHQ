// GIFMod on the OpenHydroQual engine: application entry point.
// Reuses OpenHydroQual's main window, restricted to the GIFMod component set
// (resources/gifmod_components.json) and styled after the original GIFMod.
#include "mainwindow.h"
#include <QApplication>
#include <QFileInfo>
#include <QTimer>
#include <QThread>
#include <QGraphicsView>
#include <omp.h>
#include "diagramview.h"
#include <QDockWidget>
#include <QToolBar>
#include <QMenu>
#include <QAction>
#include <QFileDialog>
#include <QMessageBox>

int main(int argc, char *argv[])
{
    omp_set_nested(0);
    omp_set_dynamic(0);
    QApplication a(argc, argv);
    QApplication::setApplicationName("GIFMod");
    a.setWindowIcon(QIcon(QString::fromStdString(RESOURCE_DIRECTORY) + "/Icons/GIFMod_template.png"));

    QString file, shot, saveas, exportohq;
    const QStringList args = a.arguments();
    for (int i = 1; i < args.size(); i++)
    {
        if (args[i] == "--screenshot" && i + 1 < args.size()) shot = args[++i];
        else if (args[i] == "--save-as" && i + 1 < args.size()) saveas = args[++i];
        else if (args[i] == "--export-ohq" && i + 1 < args.size()) exportohq = args[++i];
        else file = args[i];
    }

    MainWindow w;
    // GIFMod layout: Project Explorer (tree + properties) on the right.
    if (QDockWidget *browser = w.findChild<QDockWidget*>("dockWidget_3"))
    {
        browser->setWindowTitle(QObject::tr("Project Explorer"));
        w.addDockWidget(Qt::RightDockWidgetArea, browser);
    }
    // File > Export to OpenHydroQual...
    if (QMenu *fileMenu = w.findChild<QMenu*>("menuFilw"))
    {
        QAction *before = nullptr;
        const QList<QAction*> acts = fileMenu->actions();
        for (int i = 0; i < acts.size(); i++)
            if (acts[i]->objectName() == "actionSave_as" && i + 1 < acts.size())
                before = acts[i + 1];
        QAction *exp = new QAction(QObject::tr("Export to OpenHydroQual..."), &w);
        exp->setObjectName("actionExport_to_OHQ");
        exp->setToolTip(QObject::tr("Write the model as an OpenHydroQual .ohq file"));
        fileMenu->insertAction(before, exp);
        QObject::connect(exp, &QAction::triggered, &w, [&w]() {
            QString fn = QFileDialog::getSaveFileName(&w, QObject::tr("Export to OpenHydroQual"),
                                                      *w.GetWorkingFolder(),
                                                      QObject::tr("OpenHydroQual model (*.ohq)"));
            if (fn.isEmpty()) return;
            if (QFileInfo(fn).suffix().compare("ohq", Qt::CaseInsensitive) != 0) fn += ".ohq";
            if (w.ExportOhqModel(fn))
                QMessageBox::information(&w, "GIFMod",
                    QObject::tr("Exported to %1.\n\nKeep gifmod_components.json (and any *_gifmod_types.json) "
                                "next to it when you move the model.").arg(fn));
        });
    }
    w.resize(1500, 950);
    w.show();
    if (!file.isEmpty())
        w.OpenModelFile(QFileInfo(file).absoluteFilePath());

    if (!exportohq.isEmpty())
    {   // used by the test scripts: open, export to .ohq, quit
        return w.ExportOhqModel(QFileInfo(exportohq).absoluteFilePath()) ? 0 : 1;
    }
    if (!saveas.isEmpty())
    {   // used by the test scripts: open, save as .GIFM, quit
        return w.SaveLegacyModel(QFileInfo(saveas).absoluteFilePath()) ? 0 : 1;
    }
    if (!shot.isEmpty())
    {   // used by the test scripts to check the look of the app without a display
        for (int k = 0; k < 50; k++) { a.processEvents(); QThread::msleep(20); }
        w.grab().save(shot);
        return 0;
    }
    return a.exec();
}
