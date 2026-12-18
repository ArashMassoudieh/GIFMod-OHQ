#include "gexpr.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace gexpr {

namespace {

const std::map<char, int> kOps = {{'+', 0}, {'-', 1}, {'*', 2}, {'/', 3}, {'^', 4}, {':', 5}};
const char *kFuncs[] = {"exp", "hsd", "min", "max", "lne", "lnt", "sgm", "pos", "sq1", "sqr",
                        "frs", "fas", "ply", "mon", "sq2", "abs", "sqs", "mo1", "sig", "toy"};

bool isNum(char c) { return (c >= '0' && c <= '9') || c == '.'; }

std::string fmt(const char *f, double v)
{
    char buf[128];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}

std::string strip(std::string s)
{
    if (s.find('.') != std::string::npos)
    {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}

std::string neg(const std::string &x) { return "(0-" + x + ")"; }

} // namespace

TermPtr parse(const std::string &S)
{
    auto t = std::make_shared<Term>();
    const size_t n = S.size();
    size_t i = 0;
    while (i < n)
    {
        char ch = S[i];
        auto op = kOps.find(ch);
        if (op != kOps.end())
            t->ops.push_back(op->second);
        if (ch == '(')
        {
            int cnt = 1;
            for (size_t j = i + 1; j < n; j++)
            {
                if (S[j] == '(') cnt++;
                else if (S[j] == ')' && --cnt == 0)
                {
                    t->terms.push_back(parse(S.substr(i + 1, j - i - 1)));
                    i = j;
                    break;
                }
            }
            ch = S[i];
        }
        if (ch == '_')
        {
            const std::string name = S.substr(i + 1, 3);
            bool known = false;
            for (const char *f : kFuncs) known = known || name == f;
            int cnt = 0;
            for (size_t j = i + 4; j < n; j++)
            {
                if (S[j] == '(') cnt++;
                else if (S[j] == ')' && --cnt == 0)
                {
                    auto sub = parse(i + 5 <= j ? S.substr(i + 5, j - i - 5) : std::string());
                    sub->func = known ? name : "?" + name;
                    t->terms.push_back(sub);
                    i = j;
                    break;
                }
            }
            ch = S[i];
        }
        if (isNum(ch))
        {
            size_t j = i + 1;
            while (j < n && isNum(S[j])) j++;
            auto c = std::make_shared<Term>();
            c->kind = Term::Const;
            c->value = std::atof(S.substr(i, j - i).c_str());
            t->terms.push_back(c);
            i = j - 1;
            ch = S[i];
        }
        if (std::string("kcgseaf").find(ch) != std::string::npos)
        {
            const size_t j = S.find(']', i + 1);
            if (j == std::string::npos)
                throw Unsupported("unclosed [ in " + S);
            auto c = std::make_shared<Term>();
            c->kind = Term::Code;
            c->refKind = ch;
            c->refText = S.substr(i + 2, j - i - 2);
            t->terms.push_back(c);
            i = j;
        }
        i++;
    }
    return t;
}

std::string num(double v)
{
    std::string s = strip(fmt("%.12f", v));
    return s.empty() || s == "-0" ? "0" : s;
}

std::string exact(double v)
{
    if (v == 0 || !std::isfinite(v))
        return "0";
    const double a = std::fabs(v);
    int dec = std::max(0, 15 - int(std::floor(std::log10(a))) - 1);
    dec = std::min(dec, 40);
    char buf[512];
    std::snprintf(buf, sizeof buf, "%.*f", dec, a);
    std::string s = strip(buf);
    if (s.empty() || s == "0")
        return "0";
    return v > 0 ? s : neg(s);
}

// ---------------------------------------------------------------------------

double eval(const Term &t, const std::function<double(char, int)> &val, bool block)
{
    auto leaf = [&](const Term &x) -> double {
        if (x.kind == Term::Const) return x.value;
        if (x.kind == Term::Code) return val(x.refKind, std::atoi(x.refText.c_str()));
        return eval(x, val, block);
    };
    auto sgn = [](double x) { return double((x > 0) - (x < 0)); };
    auto mon = [](double x, double y) { const double d = 0.5 * (x + std::fabs(x)); return d / (d + y); };
    auto binop = [](double a, int op, double b) -> double {
        switch (op) {
        case 0: return a + b;
        case 1: return a - b;
        case 2: return a * b;
        case 3: return (a == 0 && b == 0) ? 0.0 : a / b;
        case 4: return std::pow(a, b);
        default: return 0.0;
        }
    };
    const std::string &f = t.func;
    if (f == "min" || f == "max" || f == "mon" || f == "mo1" || f == "sq1" || f == "sq2")
    {
        if (t.terms.size() < 2) throw Unsupported("_" + f + " needs two arguments");
        const double a = leaf(*t.terms[0]), b = leaf(*t.terms[1]);
        if (f == "min") return std::min(a, b);
        if (f == "max") return std::max(a, b);
        if (f == "mon") return mon(a, b);
        if (f == "mo1") return mon(a, b) * a + mon(-a, b) * a;
        if (f == "sq1") return 0.5 / b * (a * b + std::sqrt((a * b) * (a * b) + 1));
        if (block) return std::pow(a, (0.5 * a + b) / (a + b));
        return sgn(a) * std::pow(std::fabs(a), (0.5 * a + b) / (a + b));
    }
    const size_t nt = t.terms.size(), no = t.ops.size();
    double out = 0;
    if (nt == 1 && no == 0) out = leaf(*t.terms[0]);
    else if (nt == 1 && no == 1) out = leaf(*t.terms[0]) * (t.ops[0] == 0 ? 1 : -1);
    else if (nt == 2 && no == 1) out = binop(leaf(*t.terms[0]), t.ops[0], leaf(*t.terms[1]));
    else if (nt == 2 && no == 2)
    {
        const double s = leaf(*t.terms[0]) * (t.ops[0] == 0 ? 1 : -1);
        if (t.ops[1] == 4) out = std::pow(std::fabs(s), leaf(*t.terms[1])) * std::fabs(s) / s;
        else if (t.ops[1] == 3) out = s / leaf(*t.terms[1]);
        else out = binop(s, t.ops[1], leaf(*t.terms[1]));
    }
    else if (nt > 2 && no == nt - 1)
    {
        out = leaf(*t.terms[0]);
        for (size_t j = 1; j < nt; j++) out = binop(out, t.ops[j - 1], leaf(*t.terms[j]));
    }
    else if (nt > 2 && no == nt)
    {
        out = leaf(*t.terms[0]) * (t.ops[0] == 0 ? 1 : -1);
        for (size_t j = 1; j < nt; j++)
        {
            const double b = leaf(*t.terms[j]);
            out = t.ops[j] == 3 ? out / b : binop(out, t.ops[j], b);
        }
    }
    if (f == "exp") return std::exp(out);
    if (f == "hsd") return out > 0 ? 1.0 : 0.0;
    if (f == "lne") return std::log(out);
    if (f == "lnt") return std::log10(out);
    if (f == "sgm") return 1 / (1 + std::exp(-out));
    if (f == "pos") return 0.5 * (std::fabs(out) + out);
    if (f == "sqr") return std::sqrt(out);
    if (f == "abs") return std::fabs(out);
    if (f == "sqs") return out != 0 ? out / std::fabs(out) * std::sqrt(std::fabs(out)) : 0.0;
    if (f == "ply")
        return out < 0 ? 0 : (out > 1 ? 1 : -2.0255 * std::pow(out, 4) + 1.9813 * std::pow(out, 3) + 1.0318 * out * out + 0.0388 * out);
    return out;
}

void smoothedTable(const std::function<double(double)> &f, double lo, double hi,
                   std::vector<double> &xs, std::vector<double> &ys, int n)
{
    xs.clear();
    std::vector<double> raw;
    for (double x = lo; x <= hi; x += (hi - lo) / n)
        xs.push_back(x);
    for (double x : xs)
    {
        double y;
        try { y = f(x); } catch (...) { y = NAN; }
        raw.push_back(y);
    }
    ys.assign(raw.size(), 0);
    const int m = int(raw.size());
    for (int i = 0; i < m; i++)
    {
        const int k = std::min({2, i, m - i - 1});
        double s = 0;
        for (int j = i - k; j <= i + k; j++) s += raw[j];
        ys[i] = s / (1 + 2 * k);
    }
}

std::string rampExpression(const std::string &var, const std::vector<double> &xs,
                           const std::vector<double> &ys)
{
    for (double y : ys)
        if (!std::isfinite(y))
            throw Unsupported("lookup table has undefined values");
    std::vector<double> sl;
    for (size_t i = 0; i + 1 < xs.size(); i++)
        sl.push_back((ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]));
    const std::string v = "_min(_max(" + var + ";" + exact(xs.front()) + ");" + exact(xs.back()) + ")";
    std::string e = "(" + exact(ys[0]) + "+(" + exact(sl[0]) + "*(" + v + "-" + exact(xs[0]) + ")))";
    for (size_t i = 1; i < sl.size(); i++)
    {
        const double d = sl[i] - sl[i - 1];
        if (std::fabs(d) > 1e-12 * std::max(1.0, std::fabs(sl[i])))
            e = "(" + e + "+(" + exact(d) + "*_pos((" + v + "-" + exact(xs[i]) + "))))";
    }
    return e;
}

// ---------------------------------------------------------------------------

std::string Emitter::translate(const Term &t) const
{
    return t.func.empty() ? group(t) : func(t);
}

std::string Emitter::leaf(const Term &t) const
{
    if (t.kind == Term::Const) return num(t.value);
    if (t.kind == Term::Code) return "(" + mapper(t.refKind, t.refText) + ")";
    return translate(t);
}

static std::string bin(const std::string &a, int op, const std::string &b)
{
    switch (op) {
    case 0: return "(" + a + "+" + b + ")";
    case 1: return "(" + a + "-" + b + ")";
    case 2: return "(" + a + "*" + b + ")";
    case 3: return "(" + a + "/" + b + ")";
    case 4: return "(" + a + "^" + b + ")";
    default: throw Unsupported("operator " + std::to_string(op));
    }
}

std::string Emitter::group(const Term &t) const
{
    const size_t nt = t.terms.size(), no = t.ops.size();
    std::vector<std::string> T;
    for (const auto &x : t.terms) T.push_back(leaf(*x));
    if (nt == 0) return "0";
    if (nt == 1 && no == 0) return T[0];
    if (nt == 1 && no == 1) return t.ops[0] == 0 ? T[0] : neg(T[0]);
    if (nt == 2 && no == 1)
    {
        if (t.ops[0] == 5) throw Unsupported("bare argument list outside a function");
        return bin(T[0], t.ops[0], T[1]);
    }
    if (nt == 2 && no == 2)
    {
        const std::string s = t.ops[0] == 0 ? T[0] : neg(T[0]);
        if (t.ops[1] == 4)
            return "(_sgn(" + s + ")*(_abs(" + s + ")^" + T[1] + "))";
        return bin(s, t.ops[1], T[1]);
    }
    if (nt > 2 && no == nt - 1)
    {
        std::string out = T[0];
        for (size_t j = 1; j < nt; j++) out = bin(out, t.ops[j - 1], T[j]);
        return out;
    }
    if (nt > 2 && no == nt)
    {
        std::string out = t.ops[0] == 0 ? T[0] : neg(T[0]);
        for (size_t j = 1; j < nt; j++) out = bin(out, t.ops[j], T[j]);
        return out;
    }
    throw Unsupported("group with " + std::to_string(nt) + " terms and " + std::to_string(no) + " operators");
}

std::string Emitter::func(const Term &t) const
{
    const std::string &f = t.func;
    auto args = [&](std::string &a, std::string &b) {
        if (t.terms.size() < 2) throw Unsupported("function _" + f + " needs two arguments");
        a = leaf(*t.terms[0]);
        b = leaf(*t.terms[1]);
    };
    std::string a, b;
    if (f == "min" || f == "max") { args(a, b); return "_" + f + "(" + a + ";" + b + ")"; }
    if (f == "mon") { args(a, b); return "(_pos(" + a + ")/(_pos(" + a + ")+" + b + "))"; }
    if (f == "mo1")
    {
        args(a, b);
        const std::string m1 = "(_pos(" + a + ")/(_pos(" + a + ")+" + b + "))";
        const std::string m2 = "(_pos((0-" + a + "))/(_pos((0-" + a + "))+" + b + "))";
        return "((" + m1 + "*" + a + ")+(" + m2 + "*" + a + "))";
    }
    if (f == "sq1")
    {
        args(a, b);
        return "((0.5/" + b + ")*((" + a + "*" + b + ")+_sqr((((" + a + "*" + b + ")^2)+1))))";
    }
    if (f == "sq2")
    {
        args(a, b);
        const std::string ex = "(((0.5*" + a + ")+" + b + ")/(" + a + "+" + b + "))";
        if (block) return "(" + a + "^" + ex + ")";
        return "(_sgn(" + a + ")*(_abs(" + a + ")^" + ex + "))";
    }
    Term inner;
    inner.terms = t.terms;
    inner.ops = t.ops;
    if (f == "frs" || f == "fas")
    {
        if (frsHandler && f == "frs") return frsHandler(inner);
        return group(inner);
    }
    const std::string x = group(inner);
    if (f == "exp") return "_exp(" + x + ")";
    if (f == "hsd") return "(1-_hsd((0-" + x + ")))";
    if (f == "lne") return "_log(" + x + ")";
    if (f == "lnt") return "(_log(" + x + ")/2.302585092994)";
    if (f == "sgm") return "(1/(1+_exp((0-" + x + "))))";
    if (f == "pos") return "_pos(" + x + ")";
    if (f == "sqr") return "_sqr(" + x + ")";
    if (f == "abs") return "_abs(" + x + ")";
    if (f == "sqs") return "(_sgn(" + x + ")*_sqr(_abs(" + x + ")))";
    if (f == "ply")
    {
        const std::string c = "_min(_pos(" + x + ");1)";
        const std::string poly = "((((0-2.0255)*(" + c + "^4))+(1.9813*(" + c + "^3)))+((1.0318*(" + c + "^2))+(0.0388*" + c + ")))";
        const std::string gt1 = "(1-_hsd((1-" + x + ")))";
        return "(" + poly + "+((1-1.0264)*" + gt1 + "))";
    }
    throw Unsupported("function _" + f);
}

} // namespace gexpr
