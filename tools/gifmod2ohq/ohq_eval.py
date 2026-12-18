"""Tiny evaluator for the fully parenthesised OHQ expressions that gexpr emits,
using OHQ's semantics (aquifolium/src/Expression.cpp):
  a^b = pow(Pos(a), b); a/b = a/(b+1e-23) is NOT applied here because the
  1e-23 shift is negligible; _hsd(x) = 1 if x>=0; _sgn(x) = 1 if x>0 else -1;
  _sqr(x) = sqrt(Pos(x)).
Names are looked up through val(name)."""
import math
import re

TOK = re.compile(r'\s*(_[a-z]{3}|[A-Za-z][A-Za-z0-9_]*(?:\.[se])?|\d+(?:\.\d*)?|[()+\-*/^;])')


def tokenize(s):
    pos, out = 0, []
    while pos < len(s):
        m = TOK.match(s, pos)
        if not m:
            raise ValueError('bad token at %r' % s[pos:pos + 20])
        out.append(m.group(1))
        pos = m.end()
    return out


def evaluate(s, val):
    toks = tokenize(s)
    i = [0]

    def peek():
        return toks[i[0]] if i[0] < len(toks) else None

    def take():
        i[0] += 1
        return toks[i[0] - 1]

    def atom():
        t = take()
        if t == '(':
            v = expr()
            assert take() == ')'
            return v
        if t.startswith('_'):
            assert take() == '('
            args = [expr()]
            while peek() == ';':
                take()
                args.append(expr())
            assert take() == ')'
            return func(t, args)
        if t[0].isdigit():
            return float(t)
        return val(t)

    def expr():
        # emitted code is fully parenthesised: at most one binary op per level
        a = atom()
        if peek() in ('+', '-', '*', '/', '^'):
            op = take()
            b = atom()
            if op == '+':
                return a + b
            if op == '-':
                return a - b
            if op == '*':
                return a * b
            if op == '/':
                return a / (b + 1e-23) if b == 0 else a / b
            if op == '^':
                return math.pow(max(a, 0.0), b)
        return a

    def func(f, a):
        if f == '_min':
            return min(a[0], a[1])
        if f == '_max':
            return max(a[0], a[1])
        if f == '_exp':
            return math.exp(a[0])
        if f == '_log':
            return math.log(a[0])
        if f == '_abs':
            return abs(a[0])
        if f == '_sgn':
            return 1.0 if a[0] > 0 else -1.0
        if f == '_sqr':
            return math.sqrt(max(a[0], 0))
        if f == '_pos':
            return max(a[0], 0.0)
        if f == '_hsd':
            return 1.0 if a[0] >= 0 else 0.0
        raise ValueError(f)

    v = expr()
    assert i[0] == len(toks), 'trailing tokens in %s' % s
    return v
