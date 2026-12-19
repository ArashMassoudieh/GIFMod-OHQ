#pragma once
// Calibration across GIFMod experiments on the OpenHydroQual engine.
//
// ExperimentModel is the model type handed to OHQ's genetic algorithm and
// MCMC templates (CGA<T>, CMCMC<T>). It is the on-screen System plus the
// values of every experiment. Solving it solves one copy per experiment (its
// values, then the trial parameters, then GIFMod's run preparation) and scores
// each copy only on the observations tagged with that experiment; the
// objective is the sum, as in GIFMod.
#include "System.h"
#include "experiments.h"
#include <QString>
#include <QStringList>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace gifmodui {

class ExperimentModel : public System
{
public:
    ExperimentModel() = default;
    // experiments: (name, values) in order; shown: the experiment whose solved
    // copy supplies results (outputs, modeled observations).
    ExperimentModel(const System &sys, const std::vector<std::pair<std::string, Snapshot>> &experiments,
                    const std::string &shown);
    ExperimentModel(const ExperimentModel &) = default;
    ExperimentModel &operator=(const ExperimentModel &) = default;

    bool Solve(bool applyParameters = false, bool uniformizeOutputs = true) override;
    double GetObjectiveFunctionValue();
    double EvaluateObjectiveFunction() { return GetObjectiveFunctionValue(); }
    bool GetSolutionFailed() const { return failed; }
    bool TransferResultsFrom(ExperimentModel *other);
    // Misfit of each experiment in the last solve.
    const std::vector<std::pair<std::string, double>> &ExperimentMisfits() const { return misfits; }

private:
    std::vector<std::pair<std::string, Snapshot>> experiments;
    std::string shownName;
    std::shared_ptr<System> shown;   // solved copy of the shown experiment
    std::vector<std::pair<std::string, double>> misfits;
    double objective = 0;
    bool failed = false;
};

// The experiments of the on-screen model, for an ExperimentModel.
std::vector<std::pair<std::string, Snapshot>> CurrentExperiments(System *sys, std::string *shown);

// Observation tags: the experiment an observation belongs to.
bool ObservationInExperiment(Object *observation, const std::string &experiment);

} // namespace gifmodui
