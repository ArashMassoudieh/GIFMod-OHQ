"""Compare GIFMod hydro output with OHQ output of the translated model."""
import sys, bisect

def read_pairs(path, skip_prefixes=('names', '//')):
    lines = [l.rstrip('\n') for l in open(path)]
    header = None
    data = []
    for l in lines:
        if l.startswith('names'):
            header = [h.strip() for h in l.split(', ')[1:]]
            header = [h for h in header if h]
            continue
        if l.startswith('//') or not l.strip():
            continue
        if header is None:  # OHQ: 't, name,t, name...'
            cols = [c.strip() for c in l.split(',')]
            header = cols[1::2]
            continue
        v = [float(x) for x in l.replace(', ', ',').split(',') if x.strip()]
        data.append(v)
    series = {}
    for k, name in enumerate(header):
        ts = [(r[2 * k], r[2 * k + 1]) for r in data if len(r) > 2 * k + 1]
        series[name] = ts
    return series

_XS = {}
def interp(ts, t):
    xs = _XS.get(id(ts))
    if xs is None:
        xs = _XS[id(ts)] = [p[0] for p in ts]
    i = bisect.bisect_left(xs, t)
    if i == 0: return ts[0][1]
    if i >= len(xs): return ts[-1][1]
    (x0, y0), (x1, y1) = ts[i - 1], ts[i]
    return y0 if x1 == x0 else y0 + (y1 - y0) * (t - x0) / (x1 - x0)

def main():
    g = read_pairs(sys.argv[1]); o = read_pairs(sys.argv[2])
    KIND_MAX = {}
    for name, ts in g.items():
        if '_' in name and ts:
            k = name.split('_', 1)[0]
            KIND_MAX[k] = max(KIND_MAX.get(k, 0), max(abs(y) for _, y in ts))
    rows = []
    for name, ts in g.items():
        if '_' not in name:
            continue
        kind, obj = name.split('_', 1)
        obj = obj.replace(',', ' ').replace(';', ' ').replace('=', '-')
        target = {'S': obj + '_Storage', 'H': obj + '_head', 'Q': obj + '_flow'}.get(kind)
        if target is None or target not in o:
            continue
        t0 = ts[0][0]
        pts = [(t, y) for t, y in ts if t > t0 + 0.0201]   # skip the first two output steps
        if not pts:
            pts = ts
        diffs = [interp(o[target], t) - y for t, y in pts]
        ys = [y for _, y in pts]
        scale = 1.0 if kind == 'H' else max(abs(y) for y in ys)   # heads: absolute error in m
        scale = scale or 1.0
        floor = KIND_MAX.get(kind, 0) * 1e-3   # ignore series that are tiny for this model
        scale = max(scale, floor) if kind != 'H' else scale
        nrmse = (sum(d * d for d in diffs) / len(diffs)) ** 0.5 / scale
        mx = max(abs(d) for d in diffs) / scale
        rows.append((nrmse, mx, name))
    rows.sort(reverse=True)
    print('%-48s %10s %10s' % ('series', 'NRMSE', 'max/scale'))
    for nrmse, mx, name in rows:
        print('%-48s %10.2e %10.2e' % (name, nrmse, mx))


if __name__ == '__main__':
    main()
