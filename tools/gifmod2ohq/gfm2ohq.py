"""Translate a GIFMod model (JSON written by gfm2json from a .GIFM file) into an
OpenHydroQual script (.ohq) that uses gifmod_components.json.

Reproduces how GIFMod builds its engine objects (src/GUI/runModel.cpp
g_get_model_configuration, Medium.cpp connector defaults), so values that
GIFMod derives at run time are written out explicitly.

Usage: python3 gfm2ohq.py model.json out.ohq --templates DIR [--experiment NAME]
"""
import argparse
import csv
import json
import os
import sys

import formulas
import gen_components as gc
import units
import gexpr

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
PROPLIST = os.path.join(REPO, 'resources', 'GIFModGUIPropList.csv')
# formulas.txt is GIFMod's own file: GIFMOD_SRC = checkout of the GIFMod repository.
FORMULAS = os.path.join(os.environ.get('GIFMOD_SRC', os.path.join(REPO, '..', 'GIFMod')), 'bindata', 'formulas.txt')

BLOCK_SETTERS = {  # CMBBlock::set_val single-name codes -> fs_params slot
    'ks': 0, 'theta_s': 1, 'porosity': 1, 'theta_r': 2, 'vg_alpha': 3, 'vg_n': 4,
    'vg_m': 5, 'lambda': 6, 'sc': 7, 'storativity': 7, 'depression': 12,
    'storage_epsilon': 15, 'storage_n': 16,
}
CONN_SETTERS = {  # CConnection::set_val -> flow_params slot
    'ks': 0, 'theta_s': 1, 'theta_r': 2, 'vg_alpha': 3, 'vg_n': 4, 'vg_m': 5,
    'lambda': 6, 'nmanning': 6, 'flow_exponent': 8, 'z1': 10, 'z2': 11,
    'rating_curve_coeff': 12, 'rating_curve_power': 13, 'rating_curve_datum': 14,
    'diameter': 2, 'pipe_c': 17, 'width': 35,
}
N_SLOTS = 40


class PropList:
    def __init__(self, path):
        self.rows = []
        for r in csv.reader(open(path, encoding='latin-1')):
            if not r or r[0].startswith('//') or len(r) < 11:
                continue
            self.rows.append(dict(gui=r[1], type=r[2], sub=r[3], name=r[5], code=r[6],
                                  units=r[7], dunit=r[8], vtype=r[9], default=r[10]))

    def props(self, gui, typ, sub):
        """mProp list for an object: rows matching gui/type/subtype ('*' matches)."""
        out = []
        for r in self.rows:
            if r['gui'] == gui and r['type'] in ('*', typ) and r['sub'] in ('*', sub):
                out.append(r)
        return out


GREEK = [('~alpha', '\u03b1'), ('~beta', '\u03b2'), ('~gamma', '\u03b3'), ('~delta', '\u03b4'),
         ('~epsilon', '\u03b5'), ('~zeta', '\u03b6'), ('~eta', '\u03b7'), ('~theta', '\u03b8'),
         ('~iota', '\u03b9'), ('~kappa', '\u03ba'), ('~lambda', '\u03bb'), ('~mu', '\u03bc'),
         ('~nu', '\u03bd'), ('~xi', '\u03be'), ('~omicron', '\u03bf'), ('~pi', '\u03c0'),
         ('~rho', '\u03c1'), ('~sigmaf', '\u03c2'), ('~sigma', '\u03c3'), ('~tau', '\u03c4'),
         ('~upsilon', '\u03c5'), ('~phi', '\u03c6'), ('~chi', '\u03c7'), ('~psi', '\u03c8'),
         ('~omega', '\u03c9'), ('~^2', '\u00b2'), ('~^3', '\u00b3'), ('~1/4', '\u00bc'),
         ('~1/2', '\u00bd'), ('~3/4', '\u00be'), ('~radic', '\u221a'), ('~degree', '\u00b0')]


def reform(x):
    """XString::reform: GIFMod stores names with these characters substituted."""
    for a, b in GREEK:
        x = x.replace(a, b)
    return x


def default_value(row):
    d = row['default']
    if d in ('!', '') or d.startswith('populate') or d.startswith('...'):
        return ''
    if ';' in d:
        return d.split(';')[0].strip()
    return d


def to_float(s):
    try:
        return float(s)
    except (TypeError, ValueError):
        return 0.0   # QString::toFloat of a non-number


class GObject:
    """A GIFMod GUI object with GIFMod's property lookup (Node::val)."""

    def __init__(self, item, plist, experiment):
        self.item = item
        self.gui = {'Block': 'Block', 'Connector': 'Connector'}.get(item['GUI'], item['GUI'])
        self.type = item.get('Type', '')
        self.sub = item.get('SubType', '')
        self.rows = plist.props(self.gui, self.type, self.sub)
        props = item.get('Properties') or {}
        self.stored = {}
        for exp in ('All experiments', experiment):   # experiment value wins
            for k, v in (props.get(exp) or {}).items():
                self.stored[k.lower()] = v

    def codes(self):
        seen, out = set(), []
        for r in self.rows:
            if r['code'].lower() not in seen:
                seen.add(r['code'].lower())
                out.append(r['code'])
        return out

    def row(self, code):
        # later rows for the same code are more specific in the CSV, but
        # Node::val takes the first matching mProp
        for r in self.rows:
            if r['code'].lower() == code.lower():
                return r
        return None

    def val(self, code):
        r = self.row(code)
        if r is None:
            return ''
        s = self.stored.get(reform(r['name']).lower())
        if s is None:
            s = self.stored.get(r['name'].lower())
        if s is None:
            return default_value(r)
        v = s.get('value', '')
        unit = s.get('unit', '')
        if v != '' and unit:
            f = to_float(v)
            if f != 0:
                return repr(units.convert(f, unit, s.get('defaultUnit') or r['dunit']))
        return v

    def fval(self, code):
        return to_float(self.val(code))


class Block:
    def __init__(self, g):
        self.g = g
        self.name = g.item['Name']
        self.type = g.type
        self.fs = [0.0] * N_SLOTS
        self.fs[7] = 0.01
        self.fs[1] = 1.0
        self.fs[15] = 0.01
        self.fs[16] = 2.0
        self.A = self.V = self.S = self.z0 = 0.0
        self.vapor_diffusion = 0.0
        self.bulk_density = 1.0
        self.inflow = []
        self.rain = False
        self.h_s = None
        self.et = []
        self.warnings = []
        self._build()

    def set_val(self, code, val):
        c = code.lower()
        if c in ('a', 'area'):
            self.A = val
        elif c == 'v':
            self.V = val
        elif c == 's':
            self.S = val
        elif c == 'z0':
            self.z0 = val
        elif c == 'se':
            self.S = self.V * (val * (self.fs[1] - self.fs[2]) + self.fs[2])
        elif c == 'theta':
            self.S = self.V * val
        elif c == 'vapor_diffusion':
            self.vapor_diffusion = val
        elif c in ('bulk_density', 'bd'):
            self.bulk_density = val
        elif c == 'depth':
            self.V = self.A * val
        elif c == 'h0':
            self.S = self.A * val * self.fs[1]
        elif c in BLOCK_SETTERS:
            self.fs[BLOCK_SETTERS[c]] = val

    def _build(self):
        g = self.g
        self.set_val('a', g.fval('a'))
        self.set_val('v', g.fval('v'))
        if self.V == 0:
            self.set_val('v', self.A * g.fval('depth'))
        codes = [c for c in g.codes() if c.lower() not in ('a', 'v')]
        if any(c == 'theta_s' for c in codes):
            codes.remove('theta_s')
            codes.insert(0, 'theta_s')
        for code in codes:
            v = g.val(code)
            if v != '' and v != '.':
                self.set_val(code, to_float(v))
            if code == 'precipitation':
                self.rain = v.strip().lower() in ('yes', '1', 'true')
            if code == 'inflow' and v not in ('', '.'):
                self.inflow.append(v)
            if code == 'h_s_expression' and v.strip():
                self.h_s = v.strip()
            if code == 'evapotranspiration' and v:
                self.et.append(v)
            if code in ('buildup', 'externalflux') and v:
                self.warnings.append('%s: property %s=%s is not translated yet' % (self.name, code, v))
        if self.type in ('Pond', 'Stream', 'Catchment'):
            self.set_val('bd', 1)
            self.set_val('depth', 1)
        # Medium.cpp: complete van Genuchten m / n
        if self.fs[5] == 0 and self.fs[4] != 0:
            self.fs[5] = 1 - 1.0 / self.fs[4]
        if self.fs[4] == 0 and self.fs[5] != 0:
            self.fs[4] = 1.0 / (1.0 - self.fs[5])


class Connector:
    def __init__(self, g, blocks):
        self.g = g
        self.name = g.item['Name']
        self.type = g.type
        self.src = blocks[g.item['Source Node']]
        self.dst = blocks[g.item['Dest Node']]
        self.fp = [0.0] * N_SLOTS
        self.fp[10] = self.fp[11] = -1000000.0   # CConnection constructor
        self.fp[8] = 0.6667                       # flow_exponent
        self.A = self.d = 0.0
        self.warnings = []
        for code in g.codes():
            v = g.val(code)
            if v == '':
                continue
            c = code.lower()
            f = to_float(v)
            if c in ('a', 'area'):
                self.A = f
            elif c == 'd':
                self.d = f
            elif c == 'dam':
                self.fp[10] = self.fp[11] = f
            elif c == 'diameter':
                self.fp[2] = f
                self.A = 3.141592653589793 * (f / 2) ** 2
            elif c in CONN_SETTERS:
                self.fp[CONN_SETTERS[c]] = f
        self.flow_expression = g.val('flow_expression').strip()
        self.area_expression = g.val('area_expression').strip()
        self.pre_flow = g.val('pre_flow_filename').strip() if self.type == 'Prescribed flow' else ''

    def resolve(self, F):
        """Medium.cpp defaults for parameters, area and length."""
        b1, b2 = self.src, self.dst
        SOILISH = ('Soil', 'Darcy', 'Storage')
        SURF = ('Pond', 'Stream')
        for j in range(N_SLOTS):
            if self.fp[j] != 0:
                continue
            if b1.type in SOILISH and b2.type in SURF:
                self.fp[j] = b1.fs[j]
            if b2.type in SOILISH and b1.type in SURF:
                self.fp[j] = b2.fs[j]
            if b1.type == b2.type:
                self.fp[j] = 0.5 * (b1.fs[j] + b2.fs[j])
            elif b1.type == 'Soil':
                self.fp[j] = b1.fs[j]
            elif b2.type == 'Soil':
                self.fp[j] = b2.fs[j]
        pair = (b1.type, b2.type)
        if self.A == 0:
            self.const_area = F['const_area'].get(pair, '1').strip() != '0'
        else:
            self.const_area = True
        if self.A == 0 and self.const_area:
            if b1.type == b2.type:
                self.A = 0.5 * (b1.A + b2.A)
            elif b1.type == 'Soil':
                self.A = b1.A
            elif b2.type == 'Soil':
                self.A = b2.A
        if self.d == 0:
            if b1.type == b2.type:
                self.d = abs(b1.z0 - b2.z0)
            elif b1.type == 'Soil':
                self.d = b1.V / b1.A / 2.0
            elif b2.type == 'Soil':
                self.d = b2.V / b2.A / 2.0
        if b1.type == 'Catchment' and b2.type == 'Catchment' and self.fp[7] == 0:
            self.fp[7] = 0.667

    def ohq_type(self):
        if self.type == 'Prescribed flow':
            return 'GIFMod_Prescribed_flow_connector'
        if self.type in gc.CONNECTOR_TYPES and not self.flow_expression:
            return 'GIFMod_%s_connector' % self.type.replace(' ', '_')
        if self.type not in ('Default', '', 'Userdefined') and not self.flow_expression:
            self.warnings.append('%s: connector type %s is not translated yet' % (self.name, self.type))
        up = '' if self.src.z0 >= self.dst.z0 or RAW_CONNECTORS else '_up'
        va = '' if self.const_area else '_va'
        return 'GIFMod_%s_%s%s%s' % (self.src.type, self.dst.type, up, va)


# Test switch: write connectors as stored in the .GIFM (zeros kept, no
# direction choice) so the GIFMod app's run pass can be checked against resolve().
RAW_CONNECTORS = os.environ.get('GFM_RAW_CONNECTORS') == '1'


def clean(name):
    return name.replace(',', ' ').replace(';', ' ').replace('=', '-')


def fmt(v):
    return repr(float(v))


def block_code_value(b, code, se=None):
    """CMBBlock::get_val for the codes that appear in lookup tables."""
    if code == 9 and se is not None:
        return se
    vals = {2: b.A, 3: b.V, 4: b.S, 5: b.z0, 6: (b.V / b.A if b.A else 0.0),
            13: b.vapor_diffusion, 14: b.bulk_density}
    if code in vals:
        return vals[code]
    if code == 10:
        return se * (b.fs[1] - b.fs[2]) + b.fs[2] if se is not None else (b.S / b.V if b.V else 0)
    if 50 <= code < 100:
        return b.fs[code - 50]
    raise gexpr.Unsupported('block code %d in a lookup table' % code)


def block_table_handler(b):
    def handler(inner):
        def f(se, z0):
            def val(kind, x):
                c = int(x)
                if c == 5:
                    return z0
                return block_code_value(b, c, se)
            return gexpr.gifmod_eval(inner, val, 'block')
        xs, y0 = gexpr.smoothed_table(lambda se: f(se, 0.0), 1e-16, 2.0)
        _, y1 = gexpr.smoothed_table(lambda se: f(se, 1.0), 1e-16, 2.0)
        if all(abs(a + 1 - c) < 1e-9 for a, c in zip(y0, y1)):
            return '(bottom_elevation+%s)' % gexpr.ramp_expression('Se', xs, y0)
        _, y = gexpr.smoothed_table(lambda se: f(se, b.z0), 1e-16, 2.0)
        return gexpr.ramp_expression('Se', xs, y)
    return handler


def link_table_handler(c):
    def handler(inner):
        def f(se):
            def val(kind, x):
                code = int(x)
                if kind == 'f':
                    if code == 9:
                        return se
                    if code == 2:
                        return c.A
                    if code == 6:
                        return c.d
                    if 50 <= code < 100:
                        return c.fp[code - 50]
                    raise gexpr.Unsupported('connector code %d in a lookup table' % code)
                blk = c.src if kind == 's' else c.dst
                return block_code_value(blk, code, se)
            return gexpr.gifmod_eval(inner, val, 'link')
        xs, y = gexpr.smoothed_table(f, -0.3, 1.3)
        return gexpr.ramp_expression('Se', xs, y)
    return handler


def tabled_type(base_name, comps, custom, field, expr_text, emitter):
    out = emitter.emit(gexpr.parse(expr_text))
    key = (base_name, field, out)
    if key in custom['index']:
        return custom['index'][key]
    import copy
    name = '%s_table_%d' % (base_name, len(custom['index']) + 1)
    d = copy.deepcopy(comps[base_name])
    d[field]['expression'] = out
    d['description'] += ' (GIFMod lookup tables)'
    d['typecategory'] = 'Model-specific'
    custom['types'][name] = d
    custom['index'][key] = name
    comps[name] = d
    return name


def convert_series(path, out_dir, model_dir, column):
    """GIFMod time-series-set file (t,value pairs per column, 'names' or '//'
    header) -> OHQ two-column CSV of the named column."""
    src = path if os.path.isabs(path) else os.path.join(model_dir, path)
    names, rows = [], []
    for line in open(src, encoding='latin-1'):
        s = [x.strip() for x in line.strip().split(',')]
        if not s or not s[0]:
            continue
        if s[0].startswith('//'):
            if not names:
                names = s[1::2]
            continue
        if s[0].lower().endswith('names') or s[0].lower().endswith('name'):
            names = s[1:]
            continue
        if s[0].lower().endswith('units') or s[0].lower().endswith('unit'):
            continue
        rows.append(s)
    k = 0
    for i, n in enumerate(names):
        if n.lower() == column:
            k = i
            break
    out = os.path.join(out_dir, 'gifmod_%s_%s.csv' % (os.path.splitext(os.path.basename(src))[0], column))
    with open(out, 'w') as f:
        for r in rows:
            if len(r) > 2 * k + 1 and r[2 * k] and r[2 * k + 1]:
                f.write('%s,%s\n' % (r[2 * k], r[2 * k + 1]))
    return out


def custom_link_type(c, base, comps, custom, tables):
    """Model-local link type for a user flow/area expression (CConnection
    flow_expression / area_expression)."""
    import copy
    key = ('link', base, c.flow_expression, c.area_expression, c.src.type, c.dst.type)
    if key in custom['index']:
        return custom['index'][key]
    formula = c.flow_expression or comps[base]['gifmod_formula']['default']
    names = gc.slotnames_for(formula, c.type == 'Pipe')
    mapper = gc.LinkMapper(names)
    handler = link_table_handler(c) if tables else None
    flow = gexpr.Emitter(mapper, 'link', handler).emit(gexpr.parse(formula))
    d = copy.deepcopy(comps[base]) if base in comps else {}
    d.update({'type': 'link', 'typecategory': 'Model-specific',
              'description': 'GIFMod connector with user expression'})
    d['flow'] = {'type': 'expression', 'description': 'Flow (Q)', 'expression': flow,
                 'ask_user': 'false', 'includeinoutput': 'true', 'applylimit': 'true'}
    if c.area_expression:
        d['area'] = {'type': 'expression', 'description': 'Interface area', 'ask_user': 'false',
                     'expression': gexpr.Emitter(mapper, 'link').emit(gexpr.parse(c.area_expression)),
                     'includeinoutput': 'true'}
    d.setdefault('length', gc.value('Length (d)', 0, 'm'))
    d['Se'] = gc.expression('Effective saturation', gc.link_se(c.src.type, c.dst.type))
    for slot in mapper.used:
        d.setdefault(names[slot], gc.value(names[slot], 0))
    d['gifmod_formula'] = {'type': 'string', 'default': formula, 'ask_user': 'false'}
    name = 'GIFMod_user_link_%d' % (len(custom['index']) + 1)
    custom['types'][name] = d
    custom['index'][key] = name
    comps[name] = d
    return name


def custom_block_type(b, comps, custom):
    """A model-local copy of a block type with the block's own h-s expression."""
    import copy
    import gexpr
    base = 'GIFMod_' + b.type
    key = (base, b.h_s)
    if key in custom['index']:
        return custom['index'][key]
    name = '%s_custom_%d' % (base, len(custom['index']) + 1)
    d = copy.deepcopy(comps[base])
    d['head']['expression'] = gexpr.Emitter(gc.block_mapper(b.type), 'block').emit(gexpr.parse(b.h_s))
    d['description'] = '%s with user head expression %s' % (d['description'], b.h_s)
    d['typecategory'] = 'Model-specific'
    custom['types'][name] = d
    custom['index'][key] = name
    return name


def constant_series(out_dir, code, value):
    """GIFMod uses a constant when a climate file is missing (Medium.cpp)."""
    path = os.path.join(out_dir, 'gifmod_constant_%s.txt' % code)
    with open(path, 'w') as f:
        f.write('-100000,%s\n1000000,%s\n' % (value, value))
    return path


def translate(model, experiment, template_dir, comps_path, custom_path=None, tables=False):
    out_dir = os.path.dirname(custom_path) if custom_path else '.'
    model_dir = model.get('model_dir', out_dir)
    plist = PropList(PROPLIST)
    F = formulas.load(FORMULAS)
    comps = json.load(open(comps_path))
    items = model['items']
    exps = next((i.get('Experiments') for i in items if i.get('GUI') == 'Graphic Widget'), None) or ['experiment1']
    experiment = experiment or exps[0]
    blocks, conns, ents, warn = {}, [], {}, []
    for it in items:
        if it.get('GUI') == 'Block':
            b = Block(GObject(it, plist, experiment))
            blocks[b.name] = b
            warn += b.warnings
        elif it.get('GUI') == 'Entity':
            ents[it['Name']] = GObject(it, plist, experiment)
    for it in items:
        if it.get('GUI') == 'Connector':
            c = Connector(GObject(it, plist, experiment), blocks)
            if RAW_CONNECTORS:
                c.const_area = True     # leave the defaults to the app's run pass
            else:
                c.resolve(F)
            conns.append(c)

    proj = ents.get('Project settings')
    solver = ents.get('Solver settings')
    tmin = proj.fval('time_min') if proj else 0
    tmax = proj.fval('time_max') if proj else 1
    dt = solver.fval('dt') if solver else 0.01
    L = []
    L.append('loadtemplate; filename = %s' % os.path.join(template_dir, 'main_components.json'))
    L.append('addtemplate; filename = %s' % comps_path)
    for q, v in (('simulation_start_time', tmin), ('simulation_end_time', tmax),
                 ('initial_time_step', dt)):
        L.append('setvalue; object=system, quantity=%s, value=%s' % (q, fmt(v)))
    climate = ents.get('Climate settings')
    rain_files = [f.strip() for f in (climate.val('precipitation') if climate else '').split(';') if f.strip()]
    if len(rain_files) > 1:
        warn.append('only the first of %d precipitation files is used' % len(rain_files))
    if rain_files:
        L.append('create source;type=Precipitation,name=Precipitation,timeseries=%s' % rain_files[0])
    et_names = set()
    for b in blocks.values():
        if b.et:
            if len(b.et) > 1:
                warn.append('%s: only the first of several evapotranspiration models is used' % b.name)
            et_names.add(b.et[0])
            if abs(b.g.fval('light_reduction_factor') - 1) > 1e-12 and b.g.val('light_reduction_factor'):
                warn.append('%s: light_reduction_factor is not translated yet' % b.name)
    created_et = set()
    for name in sorted(et_names):
        e = ents.get(name)
        if e is None:
            warn.append('evapotranspiration model %s not found' % name)
            continue
        sub = e.sub.lower()
        t = {'penman': 'GIFMod_ET_Penman', 'priestley-taylor': 'GIFMod_ET_Priestley_Taylor',
             'aerodynamic': 'GIFMod_ET_Aerodynamic', 'time series': 'GIFMod_ET_Time_Series'}.get(sub)
        if t is None:
            warn.append('evapotranspiration model %s (%s) is not translated yet' % (name, e.sub))
            continue
        kv = [('type', t), ('name', clean(name))]
        if t == 'GIFMod_ET_Time_Series':
            kv.append(('time_series', e.val('time_series')))
        else:
            files = {'temperature': ('temperature', 20.0), 'solar_radiation': ('light', 0.0),
                     'wind': ('wind', 0.0), 'humidity': ('humidity', 0.0)}
            for q, (code, dflt) in files.items():
                f = climate.val(code) if climate else ''
                if not f:
                    f = constant_series(out_dir, code, dflt)
                kv.append((q, f))
            # Evaporation.cpp parameters: 0 coefficient(_wind), 3 psychrometric, 4 coefficient_light
            kv.append(('coefficient_wind', fmt(e.fval('coefficient'))))
            kv.append(('coefficient_light', fmt(e.fval('coefficient_light'))))
            psy = e.val('psychrometric_constant')
            kv.append(('psychrometric_constant', fmt(to_float(psy) if psy else 66.0)))
        L.append('create source;' + ','.join('%s=%s' % x for x in kv))
        created_et.add(name)
    custom = {'types': {}, 'index': {}}
    for b in blocks.values():
        t = 'GIFMod_' + b.type
        if t not in comps:
            warn.append('%s: block type %s is not translated yet' % (b.name, b.type))
            continue
        if b.h_s:
            t = custom_block_type(b, comps, custom)
            comps[t] = custom['types'][t]
        elif tables and '_frs' in F['h-s'].get(b.type, ''):
            em = gexpr.Emitter(gc.block_mapper(b.type), 'block', block_table_handler(b))
            t = tabled_type(t, comps, custom, 'head', F['h-s'][b.type], em)
        kv = [('type', t), ('name', clean(b.name)), ('area', b.A), ('volume', b.V),
              ('bottom_elevation', b.z0), ('Storage', b.S), ('vapor_diffusion', b.vapor_diffusion),
              ('bulk_density', b.bulk_density)]
        for slot, (name, _, _, _) in gc.BLOCK_PARAMS.items():
            kv.append((name, b.fs[slot]))
        if b.et and b.et[0] in created_et:
            kv.append(('Evapotranspiration', clean(b.et[0])))
        if rain_files and b.rain and 'Precipitation' in comps[t]:
            kv.append(('Precipitation', 'Precipitation'))
        kv += [('x', b.g.item.get('X', 0)), ('y', b.g.item.get('Y', 0)),
               ('_width', b.g.item.get('Width', 200)), ('_height', b.g.item.get('Height', 200))]
        L.append('create block;' + ','.join('%s=%s' % (k, v if isinstance(v, str) else fmt(v)) for k, v in kv))
        if b.inflow:
            if len(b.inflow) > 1:
                warn.append('%s: only the first of %d inflow files is used' % (b.name, len(b.inflow)))
            L[-1] += ',inflow=%s' % convert_series(b.inflow[0], out_dir, model_dir, 'flow')
    for c in conns:
        t = c.ohq_type()
        warn += c.warnings
        if RAW_CONNECTORS and t not in comps and t + '_up' in comps:
            t += '_up'
        if t not in comps:
            warn.append('%s: no OHQ type %s' % (c.name, t))
            continue
        formula = comps[t]['gifmod_formula']['default']
        if c.flow_expression or c.area_expression:
            t = custom_link_type(c, t, comps, custom, tables)
            formula = comps[t]['gifmod_formula']['default']
        elif tables and '_frs' in formula:
            names = gc.slotnames_for(formula, c.type == 'Pipe')
            em = gexpr.Emitter(gc.LinkMapper(names), 'link', link_table_handler(c))
            t = tabled_type(t, comps, custom, 'flow', formula, em)
        spec = comps[t]
        kv = [('from', clean(c.src.name)), ('to', clean(c.dst.name)), ('type', t), ('name', clean(c.name))]
        if t == 'GIFMod_Prescribed_flow_connector':
            if c.pre_flow:
                kv.append(('prescribed_flow', convert_series(c.pre_flow, out_dir, model_dir, 'flow')))
            else:
                warn.append('%s: prescribed-flow connector without a file' % c.name)
        if spec['area']['type'] == 'value':
            kv.append(('area', fmt(c.A)))
        kv.append(('length', fmt(c.d)))
        names = gc.slotnames_for(spec['gifmod_formula']['default'], c.type == 'Pipe')
        for slot, name in names.items():
            if name in spec and spec[name]['type'] == 'value':
                kv.append((name, fmt(c.fp[slot])))
        L.append('create link;' + ','.join('%s=%s' % kv_ for kv_ in kv))
    if custom['types']:
        json.dump(custom['types'], open(custom_path, 'w'), indent=1)
        L.insert(2, 'addtemplate; filename = %s' % custom_path)
    return '\n'.join(L) + '\n', warn


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('model')
    ap.add_argument('out')
    ap.add_argument('--templates', default=os.path.join(REPO, 'external', 'OpenHydroQual', 'resources'))
    ap.add_argument('--components', default=os.path.join(HERE, 'gifmod_components.json'))
    ap.add_argument('--experiment')
    # Default (Arash, 2026-12-18): reproduce GIFMod's smoothed lookup tables.
    ap.add_argument('--exact', dest='gifmod_tables', action='store_false',
                    help='use the exact van Genuchten formulas instead of GIFMod\'s smoothed tables')
    ap.add_argument('--gifmod-tables', dest='gifmod_tables', action='store_true',
                    help='(default) reproduce GIFMod\'s smoothed lookup tables for _frs terms')
    ap.set_defaults(gifmod_tables=True)
    a = ap.parse_args()
    custom_path = os.path.splitext(os.path.abspath(a.out))[0] + '_custom_types.json'
    script, warn = translate(json.load(open(a.model)), a.experiment, a.templates,
                             os.path.abspath(a.components), custom_path, a.gifmod_tables)
    open(a.out, 'w').write(script)
    for w in warn:
        print('warning:', w, file=sys.stderr)
