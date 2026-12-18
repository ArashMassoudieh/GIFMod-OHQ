import random, math, sys
import gexpr, ohq_eval, formulas
F = formulas.load('/root/src/GIFMod/bindata/formulas.txt')
random.seed(1)
items = [('block', k, v) for k, v in F['h-s'].items()]
for kind in ('flow', 'flow2', 'area'):
    items += [('link', '%s %s-%s' % (kind, *k), v) for k, v in F[kind].items()]
items += [('link', 'connector ' + k, v) for k, v in F['connector'].items()]
bad = 0
for ctx, name, ex in items:
    t = gexpr.parse(ex)
    em = gexpr.Emitter(lambda k, x: 'v_%s%s' % (k, x), ctx)
    try:
        out = em.emit(t)
    except gexpr.Unsupported as e:
        print('UNSUPPORTED', name, e); continue
    nmis = 0
    for trial in range(300):
        vals = {}
        def val(k, x=None):
            key = k if x is None else 'v_%s%s' % (k, x)
            if key not in vals:
                vals[key] = random.choice([random.uniform(0.01, 2), random.uniform(-1, 3), 0.5, 1.0])
            return vals[key]
        try:
            g = gexpr.gifmod_eval(t, lambda k, x: val(k, x), ctx)
        except (ValueError, ZeroDivisionError, OverflowError):
            continue
        if isinstance(g, complex) or math.isnan(g) or math.isinf(g):
            continue
        o = ohq_eval.evaluate(out, lambda n: val(n))
        if not (abs(g - o) <= 1e-9 * max(1, abs(g))):
            nmis += 1
            if nmis == 1:
                ex1 = (g, o, dict(vals))
    status = 'OK ' if nmis == 0 else 'DIFF(%d)' % nmis
    if nmis: bad += 1
    print(status, name, '' if nmis == 0 else ex1[:2])
print('formulas with differences:', bad, 'of', len(items))
