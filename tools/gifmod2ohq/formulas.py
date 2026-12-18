"""Load GIFMod's bindata/formulas.txt the way GIFMod does (later lines win)."""

BLOCK_TYPES = ['Soil', 'Pond', 'Storage', 'Catchment', 'Manhole', 'Darcy', 'Stream', 'Plant']


def canon(name):
    n = name.strip().lower()
    for b in BLOCK_TYPES:
        if b.lower() == n:
            return b
    raise KeyError(name)


def load(path):
    F = {'h-s': {}, 'flow': {}, 'flow2': {}, 'area': {}, 'const_area': {},
         'vapor': {}, 'settling': {}, 'connector': {}}
    for raw in open(path, encoding='latin-1'):
        line = raw.strip()
        if not line or line.startswith('//'):
            continue
        if '//' in line:
            line = line[:line.index('//')].strip()
        kind = line.split(',', 1)[0].strip().lower()
        if kind == 'h-s':
            _, t, e = line.split(',', 2)
            F['h-s'][canon(t)] = e.strip()
        elif kind in ('flow', 'flow2', 'area', 'const_area', 'vapor', 'settling'):
            _, a, b, e = line.split(',', 3)
            F[kind][(canon(a), canon(b))] = e.strip()
        elif kind == 'connector':
            _, n, e = line.split(',', 2)
            F['connector'][n.strip()] = e.strip()
    return F
