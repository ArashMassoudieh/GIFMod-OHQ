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
#include <QComboBox>
#include <QStatusBar>
#include <QMenuBar>
#include <QLabel>
#include "experiments.h"

int main(int argc, char *argv[])
{
    omp_set_nested(0);
    omp_set_dynamic(0);
    QApplication a(argc, argv);
    QApplication::setApplicationName("GIFMod");
    a.setWindowIcon(QIcon(QString::fromStdString(RESOURCE_DIRECTORY) + "/Icons/GIFMod_template.png"));

    QString file, shot, saveas, exportohq, experiment;
    const QStringList args = a.arguments();
    for (int i = 1; i < args.size(); i++)
    {
        if (args[i] == "--screenshot" && i + 1 < args.size()) shot = args[++i];
        else if (args[i] == "--save-as" && i + 1 < args.size()) saveas = args[++i];
        else if (args[i] == "--export-ohq" && i + 1 < args.size()) exportohq = args[++i];
        else if (args[i] == "--experiment" && i + 1 < args.size()) experiment = args[++i];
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
                    QObject::tr("Exported to:\n%1\n\nOpenHydroQual has no experiments, so a model with several "
                                "gets one file per experiment. Keep gifmod_components.json (and any "
                                "*_gifmod_types.json) next to them when you move them.").arg(w.lastExported.join("\n")));
        });
    }
    // Experiments, as in GIFMod: a combo box ("All experiments" + each one) and
    // New / Copy from current / Remove current, on a toolbar and a menu.
    {
        const QString icons = QString::fromStdString(RESOURCE_DIRECTORY) + "/Icons/";
        QToolBar *tb = new QToolBar(QObject::tr("Experiments"), &w);
        tb->setObjectName("experimentsToolbar");
        w.addToolBar(Qt::TopToolBarArea, tb);
        tb->addWidget(new QLabel(QObject::tr(" Experiment: ")));
        QComboBox *combo = new QComboBox(tb);
        combo->setObjectName("experimentsCombo");
        combo->setMinimumWidth(180);
        tb->addWidget(combo);
        QAction *aNew = tb->addAction(QIcon(icons + "GIFMod_experiment_new.png"), QObject::tr("New experiment"));
        QAction *aCopy = tb->addAction(QIcon(icons + "GIFMod_experiment_copy.png"), QObject::tr("Copy from current experiment"));
        QAction *aRemove = tb->addAction(QIcon(icons + "GIFMod_experiment_remove.png"), QObject::tr("Remove current experiment"));
        QMenu *menu = new QMenu(QObject::tr("E&xperiments"), &w);
        menu->addAction(aNew);
        menu->addAction(aCopy);
        menu->addAction(aRemove);
        if (QMenu *modelMenu = w.findChild<QMenu*>("menuModel"))
            w.menuBar()->insertMenu(modelMenu->menuAction(), menu);
        else
            w.menuBar()->addMenu(menu);

        auto &ex = gifmodui::Experiments::instance();
        auto refill = [combo, aRemove, aCopy]() {
            auto &ex = gifmodui::Experiments::instance();
            const QSignalBlocker block(combo);
            combo->clear();
            combo->addItem(gifmodui::AllExperiments());
            combo->addItems(ex.Names());
            combo->setCurrentText(ex.Current());
            aRemove->setEnabled(ex.Names().size() > 1 && !ex.IsAll());
            aCopy->setEnabled(!ex.IsAll());
        };
        ex.onChanged = refill;
        ex.Reset();
        QObject::connect(combo, &QComboBox::currentTextChanged, &w, [&w](const QString &name) {
            if (name.isEmpty()) return;
            if (gifmodui::Experiments::instance().Select(w.GetSystem(), name))
                w.ShowExperimentValues(false);
        });
        QObject::connect(aNew, &QAction::triggered, &w, [&w]() {
            auto &ex = gifmodui::Experiments::instance();
            const QString n = ex.Add(w.GetSystem(), ex.Names().first());
            w.ShowExperimentValues(true);
            w.statusBar()->showMessage(QObject::tr("%1 added").arg(n), 5000);
        });
        QObject::connect(aCopy, &QAction::triggered, &w, [&w]() {
            auto &ex = gifmodui::Experiments::instance();
            const QString from = ex.Current();
            const QString n = ex.Add(w.GetSystem(), from);
            w.ShowExperimentValues(true);
            w.statusBar()->showMessage(QObject::tr("All properties and settings copied from %1 to %2").arg(from, n), 5000);
        });
        QObject::connect(aRemove, &QAction::triggered, &w, [&w]() {
            auto &ex = gifmodui::Experiments::instance();
            const QString cur = ex.Current();
            if (ex.Names().size() < 2)
            {
                QMessageBox::information(&w, QObject::tr("Remove experiment"), QObject::tr("At least one experiment should be left."));
                return;
            }
            if (QMessageBox::question(&w, QObject::tr("Remove experiment"),
                    QObject::tr("%1 is going to be removed from the model.\nAre you sure?").arg(cur),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            if (ex.Remove(w.GetSystem(), cur))
                w.ShowExperimentValues(true);
        });
    }
    w.resize(1500, 950);
    w.show();
    if (!file.isEmpty())
        w.OpenModelFile(QFileInfo(file).absoluteFilePath());
    if (!experiment.isEmpty())
        if (QComboBox *c = w.findChild<QComboBox*>("experimentsCombo")) c->setCurrentText(experiment);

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
