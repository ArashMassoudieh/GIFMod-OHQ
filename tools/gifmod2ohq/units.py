"""Port of GIFMod's XString unit conversion (src/GUI/XString.h)."""
import math

UNI = {'\u00b2': '~^2', '\u00b3': '~^3', '\u221a': '~radic', '\u00b0': '~degree',
       '\u03bc': '~mu', '\u03b8': '~theta', '\u03b1': '~alpha', '\u03bb': '~lambda'}

UL = ['m', 'cm', 'mm', '~microm', 'km', 'in', 'ft', 'yd', 'kg', 'g', 'ton', 'lb', 'kip',
      'day', 'hr', 'min', 's', 'wk', 'L', 'N', '~degreeC', 'Pa', 'J', 'W', 'si', 'SI']
CL = [1.0, 0.01, 0.001, 1e-6, 1000, 2.54 / 100, 12 * 2.54 / 100, 3 * 12 * 2.54 / 100,
      1.0, 0.001, 1000, 451.0 / 1000, 451.0,   # sic: GIFMod's lb/kip factors
      1.0, 1 / 24.0, 1 / 24.0 / 60, 1 / 24.0 / 60 / 60, 7.0, 0.001, 9.81,
      1.0, 1.0, 1.0, 1.0, 1.0, 1.0]
OPERATORS = ['.', '/', '~^', '~radic', '~^3radic', '^', '~radical', '~^3radical']


def reform_back(u):
    for k, v in UNI.items():
        u = u.replace(k, v)
    return u


def coefficient(expr):
    pos, op = len(expr), ''
    for o in OPERATORS:
        if o in expr and expr.index(o) < pos:
            pos, op = expr.index(o), o
    if op:
        right = expr[pos + len(op):]
        left = expr[:pos] if pos else '1'
        if op in ('^', '~^'):
            return coefficient(left) ** coefficient(right)
        if op == '.':
            return coefficient(left) * coefficient(right)
        if op == '/':
            return coefficient(left) / coefficient(right)
        if op in ('~radic', '~radical'):
            return coefficient(left) * math.sqrt(coefficient(right))
        return coefficient(left) * coefficient(right) ** (1 / 3.0)
    try:
        v = float(expr)
        if v:
            return v
    except ValueError:
        pass
    return CL[UL.index(expr)] if expr in UL else 1.0


def convert(value, unit_from, unit_to):
    if not unit_from or not unit_to or value == 0:
        return value
    return value * coefficient(reform_back(unit_from)) / coefficient(reform_back(unit_to))
