// Minimal OHQ command-line runner.
//   ohq_run <model.ohq|model.json> <template_dir> <settings.json> [options]
//   --gifmod-prepare     apply the GIFMod app's run pass (GIFModApp/gifmodui.cpp)
//   --save-json <file>   write the loaded model as OpenHydroQual JSON and stop
#include "System.h"
#include "Script.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <iostream>
#include "gifmodui.h"
int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);
    if (argc < 4) { std::cerr << "usage: ohq_run model template_dir settings.json [--gifmod-prepare] [--save-json f]\n"; return 2; }
    bool prepare = false; std::string savejson;
    for (int i = 4; i < argc; i++)
    {
        std::string s = argv[i];
        if (s == "--gifmod-prepare") prepare = true;
        else if (s == "--save-json" && i + 1 < argc) savejson = argv[++i];
    }
    System *system = new System();
    system->SetDefaultTemplatePath(std::string(argv[2]) + "/");
    system->SetWorkingFolder(QFileInfo(QString::fromStdString(argv[1])).canonicalPath().toStdString() + "/");
    if (QFileInfo(argv[1]).suffix().toLower() == "json")
    {
        system->GetQuanTemplate(std::string(argv[2]) + "/main_components.json");
        system->ReadSystemSettingsTemplate(argv[3]);
        if (!system->LoadfromJson(QString::fromStdString(argv[1]))) { std::cerr << "could not load json\n"; return 1; }
    }
    else
    {
        Script scr(argv[1], system);
        system->CreateFromScript(scr, argv[3]);
    }
    system->SetSilent(true);
    for (int i = 0; i < system->GetErrorHandler()->Count(); i++) std::cerr << "error: " << system->GetErrorHandler()->at(i)->objectname << ": " << system->GetErrorHandler()->at(i)->description << "\n";
    if (!savejson.empty())
    {
        bool ok = system->SavetoJson(savejson, system->addedtemplates, false);
        std::cerr << (ok ? "saved " : "failed to save ") << savejson << "\n";
        return ok ? 0 : 1;
    }
    if (prepare)
        for (const QString &n : gifmodui::PrepareForRun(system)) std::cerr << "gifmod: " << n.toStdString() << "\n";
    system->SetOutputItems();
    system->Solve();
    std::cerr << "solved; output -> " << system->GetWorkingFolder() + system->OutputFileName() << "\n";
    system->GetOutputs().write(system->GetWorkingFolder() + system->OutputFileName());
    delete system;
    return 0;
}
