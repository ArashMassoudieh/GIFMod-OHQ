// Minimal OHQ command-line runner.
//   ohq_run <model.ohq|model.json> <template_dir> <settings.json> [options]
//   --gifmod-prepare     apply the GIFMod app's run pass (GIFModApp/gifmodui.cpp)
//   --save-json <file>   write the loaded model as OpenHydroQual JSON and stop
//   --export-ohq <file>  write a plain OpenHydroQual .ohq (as File > Export to OpenHydroQual) and stop
//   --set obj:quantity=value   change a value after loading
//   --save-gifm <file>   write the model as a legacy .GIFM and stop
//   A .GIFM model is imported first (src/legacy.cpp); the script is written
//   next to it as <name>.imported.ohq. --experiment <name> picks the experiment.
#include <QJsonDocument>
#include "System.h"
#include "Script.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <iostream>
#include <vector>
#include "gifmodui.h"
#include "experiments.h"
#include "legacy.h"
#include "calibration.h"
#include "GA.h"
#include "MCMC.h"
#include <QDir>
#include <QFile>
#include <QTextStream>
int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);
    if (argc == 6 && std::string(argv[1]) == "--patch-gifm")
    {   // ohq_run --patch-gifm in.GIFM patch.json out.GIFM resource_dir
        QFile pf(argv[3]);
        if (!pf.open(QIODevice::ReadOnly)) { std::cerr << "cannot read " << argv[3] << "\n"; return 1; }
        QString err;
        if (!legacy::PatchGifm(argv[2], QJsonDocument::fromJson(pf.readAll()).array(), argv[4], argv[5], &err))
        { std::cerr << err.toStdString() << "\n"; return 1; }
        return 0;
    }
    if (argc < 4) { std::cerr << "usage: ohq_run model template_dir settings.json [--gifmod-prepare] [--save-json f]\n"; return 2; }
    bool prepare = false, optimize = false, objectiveOnly = false, mcmcRun = false; std::string savejson, experiment, savegifm, exportohq, compareohq; std::vector<std::pair<std::string, std::string>> ops;
    for (int i = 4; i < argc; i++)
    {
        std::string s = argv[i];
        if (s == "--gifmod-prepare") prepare = true;
        else if (s == "--save-json" && i + 1 < argc) savejson = argv[++i];
        else if (s == "--experiment" && i + 1 < argc) experiment = argv[++i];
        else if (s == "--save-gifm" && i + 1 < argc) savegifm = argv[++i];
        else if (s == "--optimize") optimize = true;
        else if (s == "--mcmc") mcmcRun = true;
        else if (s == "--objective") objectiveOnly = true;
        else if ((s == "--set" || s == "--add-experiment" || s == "--select-experiment" || s == "--remove-experiment") && i + 1 < argc)
            ops.push_back({s, argv[++i]});
        else if (s == "--export-ohq" && i + 1 < argc) exportohq = argv[++i];
        else if (s == "--compare-ohq" && i + 1 < argc) compareohq = argv[++i];
    }
    std::string model = argv[1];
    if (QFileInfo(argv[1]).suffix().toLower() == "gifm")
    {
        QString err;
        const QJsonObject m = legacy::ReadGifm(argv[1], &err);
        legacy::ImportResult r;
        const QString dir = QFileInfo(argv[1]).absolutePath();
        if (m.isEmpty() || !legacy::ToScript(m, dir, dir, argv[2], QString::fromStdString(experiment), &r, &err))
        { std::cerr << "import failed: " << err.toStdString() << "\n"; return 1; }
        for (const QString &w : r.warnings) std::cerr << "warning: " << w.toStdString() << "\n";
        model = (dir + "/" + QFileInfo(argv[1]).completeBaseName() + ".imported.ohq").toStdString();
        QFile f(QString::fromStdString(model));
        f.open(QIODevice::WriteOnly | QIODevice::Text);
        QTextStream(&f) << r.script;
        f.close();
        prepare = true;
    }
    System *system = new System();
    system->SetDefaultTemplatePath(std::string(argv[2]) + "/");
    system->SetWorkingFolder(QFileInfo(QString::fromStdString(model)).canonicalPath().toStdString() + "/");
    if (QFileInfo(QString::fromStdString(model)).suffix().toLower() == "json")
    {
        system->GetQuanTemplate(std::string(argv[2]) + "/main_components.json");
        system->ReadSystemSettingsTemplate(argv[3]);
        if (!system->LoadfromJson(QString::fromStdString(model))) { std::cerr << "could not load json\n"; return 1; }
    }
    else
    {
        Script scr(model, system);
        system->CreateFromScript(scr, argv[3]);
    }
    system->SetSilent(true);
    for (int i = 0; i < system->GetErrorHandler()->Count(); i++) std::cerr << "error: " << system->GetErrorHandler()->at(i)->objectname << ": " << system->GetErrorHandler()->at(i)->description << "\n";
    // Experiments: all of a .GIFM's, or one for other models.
    auto &ex = gifmodui::Experiments::instance();
    ex.Reset();
    if (QFileInfo(argv[1]).suffix().toLower() == "gifm")
    {
        QString err;
        if (!ex.Load(QFileInfo(argv[1]).absoluteFilePath(), argv[2], system, &err, QString::fromStdString(experiment)))
            std::cerr << "experiments: " << err.toStdString() << "\n";
        gifmodui::SetLegacySource(QFileInfo(argv[1]).absoluteFilePath(), ex.Current());
    }
    for (const auto &[op, st] : ops)
    {
        if (op == "--add-experiment")
        {   std::cerr << "added " << ex.Add(system, st == "-" ? QString() : QString::fromStdString(st)).toStdString() << "\n"; continue; }
        if (op == "--select-experiment")
        {   if (!ex.Select(system, QString::fromStdString(st))) std::cerr << "no experiment " << st << "\n"; continue; }
        if (op == "--remove-experiment")
        {   if (!ex.Remove(system, QString::fromStdString(st))) std::cerr << "cannot remove " << st << "\n"; continue; }
        const size_t c = st.find(':'), e = st.find('=');
        const std::string obj = st.substr(0, c), q = st.substr(c + 1, e - c - 1), v = st.substr(e + 1);
        if (obj == "system")
        {   if (!system->SetSystemSettingsObjectProperties(q, v, false)) std::cerr << "could not set " << st << "\n"; continue; }
        Object *o = system->object(obj);
        if (!o || !o->SetProperty(q, v, true, false)) std::cerr << "could not set " << st << "\n";
    }
    if (optimize || objectiveOnly || mcmcRun)
    {   // calibration across experiments, as the app's Optimize button
        system->SetSystemSettings();
        std::string shown;
        const auto exps = gifmodui::CurrentExperiments(system, &shown);
        gifmodui::ExperimentModel model(*system, exps, shown);
        if (objectiveOnly)
        {
            model.Solve();
            for (const auto &[e, m] : model.ExperimentMisfits()) std::cerr << "misfit " << e << " " << m << "\n";
            std::cerr << "objective " << model.GetObjectiveFunctionValue() << "\n";
            return 0;
        }
        if (mcmcRun)
        {
            CMCMC<gifmodui::ExperimentModel> mc(&model);
            mc.FileInformation.outputpath = QFileInfo(QString::fromStdString(model.GetWorkingFolder())).absoluteFilePath().toStdString() + "/";
            mc.SetParameters(system->object("MCMC"));
            model.SetParameterEstimationMode(parameter_estimation_options::inverse_model);
            mc.Perform();
            std::cerr << "mcmc done\n";
            return 0;
        }
        CGA<gifmodui::ExperimentModel> ga(&model);
        ga.SetParameters(system->object("Optimizer"));
        ga.filenames.pathname = QFileInfo(QString::fromStdString(model.GetWorkingFolder())).absoluteFilePath().toStdString() + "/";
        model.SetParameterEstimationMode(parameter_estimation_options::optimize);
        if (ga.optimize() < 0) { std::cerr << "optimize: " << ga.last_error << "\n"; return 1; }
        for (unsigned int i = 0; i < ga.Model_out.Parameters().size(); i++)
            std::cerr << "parameter " << ga.Model_out.Parameters().getKeyAtIndex(i) << " = "
                      << ga.Model_out.Parameters()[i]->GetValue() << "\n";
        for (const auto &[e, m] : ga.Model_out.ExperimentMisfits()) std::cerr << "misfit " << e << " " << m << "\n";
        return 0;
    }
    if (!savegifm.empty())
    {   // as the app's Save: every experiment
        QStringList notes; QString err;
        const bool ok = gifmodui::SaveLegacy(system, QFileInfo(QString::fromStdString(savegifm)).absoluteFilePath(), argv[2], &notes, &err);
        for (const QString &x : notes) std::cerr << x.toStdString() << "\n";
        std::cerr << (ok ? "saved " : "failed: " + err.toStdString() + " ") << savegifm << "\n";
        return ok ? 0 : 1;
    }
    if (!exportohq.empty())
    {   // same as the app's File > Export to OpenHydroQual
        QStringList notes; QString err;
        QStringList written;
        const bool ok = gifmodui::ExportOhqExperiments(system, QFileInfo(QString::fromStdString(exportohq)).absoluteFilePath(), argv[2], &notes, &err, &written);
        for (const QString &w : written) std::cerr << "wrote " << w.toStdString() << "\n";
        std::cerr << (ok ? "exported " : "failed: " + err.toStdString() + " ") << exportohq << "\n";
        return ok ? 0 : 1;
    }
    if (!savejson.empty())
    {
        bool ok = system->SavetoJson(savejson, system->addedtemplates, false);
        std::cerr << (ok ? "saved " : "failed to save ") << savejson << "\n";
        return ok ? 0 : 1;
    }
    if (prepare)
        for (const QString &n : gifmodui::PrepareForRun(system)) std::cerr << "gifmod: " << n.toStdString() << "\n";
    if (!compareohq.empty())
    {   // debugging: list quantities that differ between this (prepared) model and another .ohq
        System other;
        other.SetDefaultTemplatePath(std::string(argv[2]) + "/");
        Script scr2(compareohq, &other);
        other.CreateFromScript(scr2, argv[3]);
        auto dump = [](Object *o, Object *p) {
            for (auto &kv : *o->GetVars())
            {
                Quan *a = o->Variable(kv.first), *b = p->Variable(kv.first);
                if (!b) { std::cout << o->GetName() << ":" << kv.first << " missing\n"; continue; }
                std::string ea = a->GetType() == Quan::_type::expression ? a->GetExpression()->ToString() : "";
                std::string eb = b->GetType() == Quan::_type::expression ? b->GetExpression()->ToString() : "";
                std::string va = a->GetProperty(), vb = b->GetProperty();
                if (ea != eb || va != vb || a->GetType() != b->GetType())
                    std::cout << o->GetName() << ":" << kv.first << " type " << int(a->GetType()) << "/" << int(b->GetType())
                              << " val [" << va << "] [" << vb << "] expr [" << ea.substr(0,80) << "] [" << eb.substr(0,80) << "]\n";
            }
        };
        for (unsigned i = 0; i < system->BlockCount(); i++)
        { Object *p = other.object(system->block(i)->GetName()); if (p) dump(system->block(i), p); else std::cout << system->block(i)->GetName() << " missing\n"; }
        for (unsigned i = 0; i < system->LinksCount(); i++)
        { Object *p = other.object(system->link(i)->GetName()); if (p) dump(system->link(i), p); else std::cout << system->link(i)->GetName() << " missing\n"; }
        for (unsigned i = 0; i < system->SourcesCount(); i++)
        { Object *p = other.object(system->source(i)->GetName()); if (p) dump(system->source(i), p); }
        return 0;
    }
    system->SetSystemSettings();   // as the GUI's Run does (applies settings.json values to the solver)
    system->SetOutputItems();
    system->Solve();
    std::cerr << "solved; output -> " << system->GetWorkingFolder() + system->OutputFileName() << "\n";
    system->GetOutputs().write(system->GetWorkingFolder() + system->OutputFileName());
    delete system;
    return 0;
}
