// GIFMod (CStringOP) expressions: parsing with GIFMod's own semantics,
// evaluation, and translation into OpenHydroQual expressions.
// C++ port of tools/gifmod2ohq/gexpr.py; see that file for the rules.
#pragma once

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace gexpr {

struct Unsupported : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Term {
    enum Kind { Group, Const, Code } kind = Group;
    std::vector<std::shared_ptr<Term>> terms;
    std::vector<int> ops;          // 0 + 1 - 2 * 3 / 4 ^ 5 :
    double value = 0;              // Const
    char refKind = 0;              // Code: f s e c g k a
    std::string refText;           // Code: text inside the brackets
    std::string func;              // function name (no underscore), "" if none
};

using TermPtr = std::shared_ptr<Term>;

TermPtr parse(const std::string &s);

// Fixed-point text, never exponent notation; negatives as (0-x).
std::string exact(double v);
std::string num(double v);

// Reference evaluator (GIFMod semantics). val(kind, index) supplies codes.
double eval(const Term &t, const std::function<double(char, int)> &val, bool blockContext);

// GIFMod CFunction table: n steps from lo to hi, 5-point moving average.
void smoothedTable(const std::function<double(double)> &f, double lo, double hi,
                   std::vector<double> &xs, std::vector<double> &ys, int n = 100);

// Piecewise-linear interpolation of the table as an OHQ expression in var.
std::string rampExpression(const std::string &var, const std::vector<double> &xs,
                           const std::vector<double> &ys);

class Emitter {
public:
    using Mapper = std::function<std::string(char, const std::string &)>;
    using FrsHandler = std::function<std::string(const Term &inner)>;
    Emitter(Mapper m, bool blockContext, FrsHandler frs = nullptr)
        : mapper(std::move(m)), block(blockContext), frsHandler(std::move(frs)) {}
    std::string translate(const Term &t) const;

private:
    std::string leaf(const Term &t) const;
    std::string group(const Term &t) const;
    std::string func(const Term &t) const;
    Mapper mapper;
    bool block;
    FrsHandler frsHandler;
};

}
