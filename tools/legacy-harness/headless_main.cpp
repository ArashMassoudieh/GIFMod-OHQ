#include <QDialog>
#include <QThread>
// Headless driver for the legacy GIFMod engine: builds a model from a wizard
// template (or loads a .GIFM file), saves it, runs it forward, and leaves the
// engine's output files next to the saved model. Used to record golden results.
#include <sstream>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <list>
#include <memory>
#include <functional>
#include <algorithm>
#include <QtWidgets>
#include <QtPrintSupport>
#include <armadillo>
#include "mainwindow.h"
#include "GWidget.h"
#include "Wizard/Wizard_Script_Reader.h"
#include "MediumSet.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QTimer>
#include <QMessageBox>
#include <cstdio>

static int usage() {
    fprintf(stderr, "usage: gifmod_headless (--wiz file.wiz --params p.txt | --model file.GIFM) --out dir [--norun]\n");
    return 2;
}

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QString wizFile, paramFile, modelFile, outDir, shot; bool run = true, validate = true;
    QStringList a = app.arguments();
    for (int i = 1; i < a.size(); i++) {
        if (a[i] == "--wiz" && i + 1 < a.size()) wizFile = a[++i];
        else if (a[i] == "--params" && i + 1 < a.size()) paramFile = a[++i];
        else if (a[i] == "--model" && i + 1 < a.size()) modelFile = a[++i];
        else if (a[i] == "--out" && i + 1 < a.size()) outDir = a[++i];
        else if (a[i] == "--norun") run = false;
        else if (a[i] == "--screenshot" && i + 1 < a.size()) shot = a[++i];
        else if (a[i] == "--novalidate") validate = false;
        else return usage();
    }
    if (outDir.isEmpty() || (wizFile.isEmpty() == modelFile.isEmpty())) return usage();
    outDir = QDir(outDir).absolutePath();
    QDir().mkpath(outDir);
    if (!wizFile.isEmpty()) wizFile = QFileInfo(wizFile).absoluteFilePath();
    if (!paramFile.isEmpty()) paramFile = QFileInfo(paramFile).absoluteFilePath();
    if (!modelFile.isEmpty()) modelFile = QFileInfo(modelFile).absoluteFilePath();

    QDir::setCurrent(QApplication::applicationDirPath());
    QString props = QApplication::applicationDirPath() + "/GIFModGUIPropList.csv";
    MainWindow w(nullptr, "Green Infrastructure Flexible Modeling System", "GIFMod", "GIFM", props);
    w.afterInit();
    GraphWidget *gw = w.mainGraphWidget;

    QString saved = outDir + "/model.GIFM";
    if (!wizFile.isEmpty()) {
        Wizard_Script_Reader wiz(wizFile);
        wiz.mproplist = gw->mList;
        if (!paramFile.isEmpty()) {
            QFile pf(paramFile);
            if (!pf.open(QIODevice::ReadOnly)) { fprintf(stderr, "cannot open params\n"); return 3; }
            QTextStream ts(&pf);
            while (!ts.atEnd()) {
                QString line = ts.readLine().trimmed();
                if (line.isEmpty() || line.startsWith("#")) continue;
                int eq = line.indexOf('=');
                QString key = line.left(eq).trimmed(), val = line.mid(eq + 1).trimmed(), unit;
                int lb = val.indexOf('[');
                if (lb >= 0 && val.endsWith(']')) { unit = val.mid(lb + 1, val.size() - lb - 2); val = val.left(lb).trimmed(); }
                if (!wiz.get_parameters().contains(key)) { fprintf(stderr, "unknown wizard parameter: %s\n", qPrintable(key)); continue; }
                XString x(val);
                if (!unit.isEmpty()) x.setUnit(unit);
                wiz.get_parameters()[key].set_value(x);
            }
        }
        QStringList errors = wiz.validate();
        for (const QString &e : errors) fprintf(stderr, "wizard: %s\n", qPrintable(e));
        if (!errors.isEmpty() && validate) return 4;
        QList<CCommand> cmds = wiz.get_script_commands();
        QFile sf(outDir + "/wizard_commands.scr");
        if (sf.open(QIODevice::WriteOnly)) { QTextStream o(&sf); for (auto &c : cmds) o << c.toQString() << "\n"; }
        gw->runCommands(cmds);
    } else {
        // Loading can raise modal message boxes too; dismiss them.
        static QTimer loadKiller; loadKiller.setInterval(500);
        QObject::connect(&loadKiller, &QTimer::timeout, [] {
            for (QWidget *top : QApplication::topLevelWidgets())
                if (auto *mb = qobject_cast<QMessageBox *>(top)) if (mb->isVisible()) { fprintf(stderr, "messagebox: %s\n", qPrintable(mb->text())); mb->accept(); }
                else if (auto *dl = qobject_cast<QDialog *>(top)) if (dl->isVisible() && dl->isModal()) { fprintf(stderr, "dialog: %s\n", qPrintable(dl->windowTitle())); dl->accept(); }
        });
        loadKiller.start();
        bool okl=false; QMetaObject::invokeMethod(&w, "loadModel", Qt::DirectConnection, Q_RETURN_ARG(bool, okl), Q_ARG(QString, modelFile)); if (!okl) { fprintf(stderr, "cannot load model\n"); return 5; }
        gw->modelSet->load(gw, w.rtw);
    }
    bool oks=false; QMetaObject::invokeMethod(&w, "saveModel", Qt::DirectConnection, Q_RETURN_ARG(bool, oks), Q_ARG(QString&, saved)); if (!oks) { fprintf(stderr, "cannot save model\n"); return 6; }
    w.setModelFileName(saved);
    if (!shot.isEmpty()) {
        w.resize(1500, 950); w.show();
        for (int k = 0; k < 50; k++) { app.processEvents(); QThread::msleep(20); }
        gw->fitInView(gw->scene()->itemsBoundingRect(), Qt::KeepAspectRatio);
        for (int k = 0; k < 20; k++) app.processEvents();
        w.grab().save(shot);
        fprintf(stderr, "screenshot %s\n", qPrintable(shot));
        return 0;
    }
    fprintf(stderr, "saved %s (%d blocks, %d connectors)\n", qPrintable(saved), gw->Nodes().size(), gw->Edges().size());
    if (run) {
        // Dismiss any modal message box the engine raises so the run cannot hang.
        QTimer killer; killer.setInterval(500);
        QObject::connect(&killer, &QTimer::timeout, [] {
            for (QWidget *top : QApplication::topLevelWidgets())
                if (auto *mb = qobject_cast<QMessageBox *>(top)) if (mb->isVisible()) { fprintf(stderr, "messagebox: %s\n", qPrintable(mb->text())); mb->accept(); }
        });
        killer.start();
        QMetaObject::invokeMethod(&w, "on_actionRun_Model_triggered", Qt::DirectConnection);
        QMetaObject::invokeMethod(&w, "saveModel", Qt::DirectConnection, Q_RETURN_ARG(bool, oks), Q_ARG(QString&, saved));
    }
    QFile lf(outDir + "/gifmod_log.txt");
    if (lf.open(QIODevice::WriteOnly)) { QTextStream o(&lf); o << gw->logW->text(); }
    return 0;
}
