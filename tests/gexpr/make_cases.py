"""Writes cases.json: GIFMod formulas from formulas.txt with the Python
emitter's output and evaluator values, for test_gexpr.cpp."""
import json, math, sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '../../tools/gifmod2ohq'))
import gexpr
src = sys.argv[1]
cases = []
for line in open(src, encoding='latin-1'):
    parts = [p.strip() for p in line.strip().split(',')]
    if len(parts) < 2 or parts[0].startswith('//'):
        continue
    expr = parts[-1]
    if '[' not in expr:
        continue
    for block in (False, True):
        mapper = lambda k, x: 'K%s%s' % (k, x)
        try:
            t = gexpr.parse(expr)
            em = gexpr.Emitter(mapper, 'block' if block else 'link').emit(t)
        except Exception as e:
            em = 'UNSUPPORTED'
        def val(k, x):
            return 0.3 + 0.01 * (int(x) % 37) + (0.2 if k == 's' else 0.0)
        try:
            v = gexpr.gifmod_eval(t, val, 'block' if block else 'link')
            v = v if math.isfinite(v) else None
        except Exception:
            v = None
        cases.append(dict(expr=expr, block=block, emitted=em, value=v))
xs, ys = gexpr.smoothed_table(lambda s: math.sin(3 * s) + s * s, 1e-16, 2.0)
ramp = gexpr.ramp_expression('Se', xs, ys)
json.dump(dict(cases=cases, ramp=ramp, exact=[[v, gexpr.exact(v)] for v in (1.5, -0.25, 1e-7, 123456.789, 3.0)]),
          open('cases.json', 'w'), indent=0)
print(len(cases), 'cases')
