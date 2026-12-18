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

int main(int argc, char *argv[])
{
    omp_set_nested(0);
    omp_set_dynamic(0);
    QApplication a(argc, argv);
    QApplication::setApplicationName("GIFMod");
    a.setWindowIcon(QIcon(QString::fromStdString(RESOURCE_DIRECTORY) + "/Icons/GIFMod_template.png"));

    QString file, shot, saveas;
    const QStringList args = a.arguments();
    for (int i = 1; i < args.size(); i++)
    {
        if (args[i] == "--screenshot" && i + 1 < args.size()) shot = args[++i];
        else if (args[i] == "--save-as" && i + 1 < args.size()) saveas = args[++i];
        else file = args[i];
    }

    MainWindow w;
    // GIFMod layout: Project Explorer (tree + properties) on the right.
    if (QDockWidget *browser = w.findChild<QDockWidget*>("dockWidget_3"))
    {
        browser->setWindowTitle(QObject::tr("Project Explorer"));
        w.addDockWidget(Qt::RightDockWidgetArea, browser);
    }
    w.resize(1500, 950);
    w.show();
    if (!file.isEmpty())
        w.OpenModelFile(QFileInfo(file).absoluteFilePath());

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
