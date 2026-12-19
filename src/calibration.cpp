#include "calibration.h"
#include "gifmodui.h"
#include "observation.h"

namespace gifmodui {

bool ObservationInExperiment(Object *o, const std::string &experiment)
{
    if (!o || !o->HasQuantity("gifmod_experiment")) return true;
    const std::string tag = o->Variable("gifmod_experiment")->GetProperty();
    return tag.empty() || tag == AllExperiments() || tag == experiment;
}

std::vector<std::pair<std::string, Snapshot>> CurrentExperiments(System *sys, std::string *shown)
{
    Experiments &ex = Experiments::instance();
    ex.Capture(sys);   // what is on screen belongs to the current experiment
    std::vector<std::pair<std::string, Snapshot>> out;
    for (const QString &n : ex.Names())
    {
        const Snapshot *s = ex.Values(n);
        out.push_back({n.toStdString(), s ? *s : Snapshot()});
    }
    if (out.empty()) out.push_back({"experiment1", Snapshot()});
    if (shown)
        *shown = ex.IsAll() || ex.Current().isEmpty() ? out.front().first : ex.Current().toStdString();
    return out;
}

ExperimentModel::ExperimentModel(const System &sys, const std::vector<std::pair<std::string, Snapshot>> &exps,
                                 const std::string &shownExperiment)
    : System(sys), experiments(exps), shownName(shownExperiment)
{
    if (experiments.empty()) experiments.push_back({"experiment1", Snapshot()});
    fit_measures.assign(ObservationsCount() * 3, 0.0);
}

bool ExperimentModel::Solve(bool, bool uniformizeOutputs)
{
    objective = 0;
    failed = false;
    misfits.clear();
    fit_measures.assign(ObservationsCount() * 3, 0.0);
    for (const auto &[name, values] : experiments)
    {
        auto copy = std::make_shared<System>(static_cast<const System &>(*this));
        if (!values.empty()) ApplySnapshot(copy.get(), values);
        PrepareForRun(copy.get());   // applies the trial parameters first
        copy->Solve(false, uniformizeOutputs);
        if (copy->GetSolutionFailed()) failed = true;
        double m = 0;
        for (unsigned int i = 0; i < copy->ObservationsCount(); i++)
        {
            Observation *o = copy->observation(i);
            if (!ObservationInExperiment(o, name)) continue;
            m += o->CalcMisfit();
            for (unsigned int k = 0; k < 3 && k < o->fit_measures.size() && i * 3 + k < fit_measures.size(); k++)
                fit_measures[i * 3 + k] = o->fit_measures[k];
        }
        misfits.push_back({name, m});
        objective += m;
        if (name == shownName || !shown) shown = copy;
    }
    return !failed;
}

double ExperimentModel::GetObjectiveFunctionValue()
{
    return failed ? 1e18 : objective;
}

bool ExperimentModel::TransferResultsFrom(ExperimentModel *other)
{
    if (!other || !other->shown) return false;
    objective = other->objective;
    failed = other->failed;
    misfits = other->misfits;
    fit_measures = other->fit_measures;
    shown = other->shown;
    return System::TransferResultsFrom(other->shown.get());
}

} // namespace gifmodui
