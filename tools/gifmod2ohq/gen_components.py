"""Generate gifmod_components.json, an OpenHydroQual template that reproduces
GIFMod's hydraulics (bindata/formulas.txt) block type by block type and
connector by connector.

Usage: python3 gen_components.py formulas.txt out.json
"""
import json
import sys

import formulas
import gexpr

# Block types that get an OHQ type. Manhole has no storage-head relation in
# formulas.txt; Plant needs upwinded connector codes (planned for later).
BLOCKS = ['Soil', 'Pond', 'Storage', 'Catchment', 'Darcy', 'Stream']
# GIFMod's block colours (src/GUI/node.cpp: QColor(...).light(120) radial gradients)
GRADIENTS = {
    'Soil': '255,255,51;154,154,0', 'Catchment': '154,154,154;0,0,0', 'Pond': '51,255,255;0,154,154',
    'Stream': '51,51,255;0,0,154', 'Storage': '192,192,197;154,154,154', 'Darcy': '0,154,154;154,154,154',
}
RAIN_BLOCKS = ('Pond', 'Catchment', 'Stream')
SOIL_FAMILY = {'Soil', 'Plant', 'Darcy', 'Storage'}

# fs_params slots (StringOP.h: physical_params) with CMBBlock constructor defaults
BLOCK_PARAMS = {
    0: ('ks', 0, 'Saturated hydraulic conductivity', 'm/day'),
    1: ('theta_s', 1, 'Saturated moisture content', ''),
    2: ('theta_r', 0, 'Residual moisture content', ''),
    3: ('vg_alpha', 0, 'van Genuchten alpha', '1/m'),
    4: ('vg_n', 0, 'van Genuchten n', ''),
    5: ('vg_m', 0, 'van Genuchten m', ''),
    6: ('lambda', 0, 'Pore connectivity (lambda)', ''),
    7: ('storativity', 0.01, 'Specific storage', '1/m'),
    12: ('depression_storage', 0, 'Depression storage', 'm'),
    15: ('storage_epsilon', 0.01, 'Storage epsilon', ''),
    16: ('storage_n', 2, 'Storage exponent', ''),
}

# Connector flow_params slots. Slot meanings overlap (Connection.h:
# physical_params_Q); the name is chosen by the formula that uses it.
LINK_PARAMS = {
    0: 'ks', 1: 'theta_s', 2: 'theta_r', 3: 'vg_alpha', 4: 'vg_n', 5: 'vg_m',
    6: 'lambda', 7: 'storativity', 8: 'flow_exponent', 10: 'z1', 11: 'z2',
    12: 'rating_curve_coeff', 13: 'rating_curve_power', 14: 'rating_curve_datum',
    17: 'pipe_c', 35: 'width',
}
SURFACE_SLOTS = {6: 'n_manning'}
PIPE_SLOTS = {2: 'diameter'}

SLOT_DEFAULTS = {'flow_exponent': 0.6667, 'z1': -1000000, 'z2': -1000000}

CONNECTOR_TYPES = {  # GIFMod connector type -> formulas.txt connector entry
    'Darcy': 'QDarcy', 'Pipe': 'Pipe2', 'Normal Flow': 'Normal', 'Rating Curve': 'Rating_curve',
}


def block_mapper(btype):
    def m(kind, x):
        if kind != 'f':
            raise gexpr.Unsupported('%s[%s] in a block expression' % (kind, x))
        return block_code(int(x))
    return m


def block_code(c):
    names = {1: 'head', 2: 'area', 3: 'volume', 4: 'Storage', 5: 'bottom_elevation',
             9: 'Se', 10: 'theta', 13: 'vapor_diffusion', 14: 'bulk_density'}
    if c in names:
        return names[c]
    if c == 6:
        return '(volume/area)'
    if c in (7, 12):
        return '0'
    if 50 <= c < 100 and (c - 50) in BLOCK_PARAMS:
        return BLOCK_PARAMS[c - 50][0]
    raise gexpr.Unsupported('block code f[%d]' % c)


class LinkMapper:
    def __init__(self, slotnames):
        self.slotnames = slotnames
        self.used = set()

    def __call__(self, kind, x):
        c = int(x)
        if kind in ('s', 'e'):
            b = block_code(c)
            if b == '0':
                return '0'
            if b.startswith('('):
                return '(volume.%s/area.%s)' % (kind, kind)
            return '%s.%s' % (b, kind)
        if c == 2:
            return 'area'
        if c == 6:
            return 'length'
        if c == 9:
            return 'Se'
        if c in (1, 3, 4, 5):
            raise gexpr.Unsupported('upwinded connector code f[%d]' % c)
        if 50 <= c < 100 and (c - 50) in self.slotnames:
            self.used.add(c - 50)
            return self.slotnames[c - 50]
        raise gexpr.Unsupported('connector code f[%d]' % c)


def slotnames_for(expr, pipe=False):
    names = dict(LINK_PARAMS)
    if 'f[85]' in expr or 'f[58]' in expr:
        names.update(SURFACE_SLOTS)
    if pipe:
        names.update(PIPE_SLOTS)
    return names


def link_se(src, dst):
    """Connection::get_val(Effective_Moisture)."""
    if src in SOIL_FAMILY:
        if dst in SOIL_FAMILY:
            return '_max(Se.s;Se.e)'
        return 'Se.s'
    if dst in ('Soil', 'Plant'):
        return 'Se.e'
    return '0'


def value(desc, default=None, unit=None, ask=True, out=False, estimate=True):
    q = {'type': 'value', 'description': desc, 'ask_user': 'true' if ask else 'false',
         'includeinoutput': 'true' if out else 'false'}
    if ask:
        q['delegate'] = 'UnitBox' if unit else 'ValueBox'
    if unit:
        q['unit'] = unit
    if default is not None:
        q['default'] = gexpr.num(default)
    if estimate:
        q['estimate'] = 'true'
    return q


def expression(desc, expr, out=True, unit=None):
    q = {'type': 'expression', 'description': desc, 'expression': expr,
         'ask_user': 'false', 'includeinoutput': 'true' if out else 'false'}
    if unit:
        q['unit'] = unit
    return q


def string_field(desc, default='', ask=True):
    q = {'type': 'string', 'description': desc, 'default': default,
         'ask_user': 'true' if ask else 'false', 'includeinoutput': 'false'}
    if ask:
        q['delegate'] = 'String'
    return q


def add_gifmod_fields(d, formula, user_field, user_desc, area_field=False):
    """Fields the GIFMod app reads when it prepares a run (src/gifmodui.cpp):
    the GIFMod formula behind the type, the user's own expression in GIFMod
    syntax (empty = use the formula), and for formulas with GIFMod lookup
    tables (_frs) whether to reproduce the tables or use the exact formula."""
    d['gifmod_formula'] = string_field('GIFMod formula', formula, ask=False)
    d[user_field] = string_field(user_desc)
    if area_field:
        d['area_expression'] = string_field('User interface area expression (GIFMod syntax)')
    if '_frs' in formula:
        d['retention_curve'] = {'type': 'string', 'description': 'Retention curve evaluation',
                                'delegate': 'ComboBox;items:GIFMod tables,Exact formula',
                                'default': 'GIFMod tables', 'ask_user': 'true', 'includeinoutput': 'false'}


def make_block(btype, F):
    em = gexpr.Emitter(block_mapper(btype), 'block')
    head = em.emit(gexpr.parse(F['h-s'][btype]))
    d = {
        'type': 'block', 'typecategory': 'Blocks',
        'description': 'GIFMod %s block' % btype,
        'icon': {'filename': 'GIFMod_%s.png' % btype, 'gradient': GRADIENTS[btype]},
        'Storage': {'type': 'balance', 'massbalance': 'true', 'flow': 'flow', 'inflow': 'inflow',
                    'includeinoutput': 'true', 'description': 'Water storage (S)',
                    'ask_user': 'true', 'delegate': 'UnitBox', 'unit': 'm~^3', 'estimate': 'true'},
        'inflow': {'type': 'timeseries', 'description': 'Inflow', 'ask_user': 'true',
                   'delegate': 'Browser', 'includeinoutput': 'true', 'unit': 'm~^3/day'},
        'area': value('Bottom area (A)', 0, 'm~^2'),
        'volume': value('Volume (V)', 0, 'm~^3'),
        'bottom_elevation': value('Bottom elevation (z0)', 0, 'm'),
        'vapor_diffusion': value('Vapor diffusion coefficient', 0, 'm~^2/day'),
        'bulk_density': value('Bulk density', 1, 'kg/m~^3'),
        'head': expression('Hydraulic head (H)', head, unit='m'),
    }
    for slot, (name, dflt, desc, unit) in BLOCK_PARAMS.items():
        d[name] = value(desc, dflt, unit or None)
    if btype in ('Soil', 'Darcy'):
        d['Se'] = expression('Effective saturation', '((Storage/volume)-theta_r)/(theta_s-theta_r)')
        d['theta'] = expression('Moisture content', 'Storage/volume')
    else:
        d['Se'] = expression('Effective saturation',
                             '((_pos(Storage)/volume)-theta_r)/(theta_s-theta_r)')
        d['theta'] = expression('Moisture content',
                                '_pos(Storage)/(_pos(Storage)+(0.00001*area))')
    d['Evapotranspiration'] = {'type': 'source', 'includeinoutput': 'true',
                               'description': 'Evapotranspiration', 'ask_user': 'true',
                               'delegate': 'ComboBox;Sources', 'unit': 'm~^3/day'}
    d['Storage']['inflow'] = 'inflow,Evapotranspiration'
    if btype in RAIN_BLOCKS:
        # GIFMod adds rain only to Pond, Catchment and Stream blocks (Medium.cpp)
        d['Precipitation'] = {'type': 'source', 'includeinoutput': 'true', 'description': 'Precipitation',
                              'ask_user': 'true', 'delegate': 'ComboBox;Sources', 'unit': 'm~^3/day'}
        d['Storage']['inflow'] = 'inflow,Precipitation,Evapotranspiration'
    d['helptext'] = 'Block equivalent to the GIFMod %s block (formulas.txt h-s relation).' % btype
    add_gifmod_fields(d, F['h-s'][btype], 'h_s_expression', 'User head-storage expression (GIFMod syntax)')
    return d


def make_link(name, desc, expr, src=None, dst=None, area_expr=None, pipe=False):
    names = slotnames_for(expr, pipe)
    mapper = LinkMapper(names)
    em = gexpr.Emitter(mapper, 'link')
    flow = em.emit(gexpr.parse(expr))
    area_ohq = None
    if area_expr:
        area_ohq = gexpr.Emitter(mapper, 'link').emit(gexpr.parse(area_expr))
    d = {'type': 'link', 'typecategory': 'Connectors', 'description': desc,
         'icon': {'filename': 'GIFMod_connector.png'}}
    if area_ohq:
        d['area'] = expression('Interface area', area_ohq, unit='m~^2')
    else:
        d['area'] = value('Interface / cross-sectional area', 0, 'm~^2', out=True)
    d['length'] = value('Length (d)', 0, 'm')
    if src is not None:
        d['Se'] = expression('Effective saturation', link_se(src, dst))
    elif 'Se' in flow:
        d['Se'] = expression('Effective saturation', '0')
    for slot in sorted(mapper.used):
        # Connection constructor defaults (Connection.cpp): flow_exponent 0.6667,
        # z1 = z2 = -1e6 (no dam). Other slots stay 0 = inherit from the blocks.
        d[names[slot]] = value(names[slot].replace('_', ' '), SLOT_DEFAULTS.get(names[slot], 0))
    d['flow'] = expression('Flow (Q)', flow, unit='m~^3/day')
    # GIFMod scales outflow from a block whose storage would turn negative
    # (Medium.cpp setzero/outflow_corr_factor); OHQ's equivalent is applylimit.
    d['flow']['applylimit'] = 'true'
    d['color'] = {'type': 'string', 'default': '0,0,0'}
    add_gifmod_fields(d, expr, 'flow_expression', 'User flow expression (GIFMod syntax)', area_field=True)
    return d


def ts(desc, unit=None):
    q = {'type': 'timeseries', 'description': desc, 'ask_user': 'true', 'delegate': 'Browser',
         'includeinoutput': 'true'}
    if unit:
        q['unit'] = unit
    return q


def et_sources():
    """GIFMod evapotranspiration models (Evaporation.cpp) as OHQ sources.
    GIFMod's rate is a loss (m^3/day, positive); an OHQ source adds water, so
    the rate is negated. coefficient = block area (f[2])."""
    common = {
        'temperature': ts('Air temperature (C); GIFMod uses 20 C without a file'),
        'solar_radiation': ts('Solar radiation (W/m^2)'),
        'wind': ts('Wind speed (m/s)'),
        'humidity': ts('Relative humidity (fraction)'),
        'e_s': expression('Saturated vapor pressure (Pa)', '611*_exp(17.27*temperature/(237.3+temperature))'),
        'Delta': expression('Slope of the vapor pressure curve', '4098*e_s/((237.3+temperature)^2)'),
        'l_v': expression('Latent heat of evaporation', '2501000-(2370*temperature)'),
        'Er': expression('Radiation term', 'solar_radiation/(1000*l_v)'),
        'Ea': expression('Aerodynamic term', '0.0000000000152279*wind*e_s*(1-humidity)*coefficient_wind'),
        'coefficient': expression('Block area', 'area', out=False),
        'coefficient_wind': value('Wind coefficient', 0),
        'coefficient_light': value('Solar-radiation coefficient', 0),
        'psychrometric_constant': value('Psychrometric constant (Pa/C)', 66, 'Pa/~degreeC'),
        'name': {'description': 'Name', 'type': 'string', 'ask_user': 'true', 'delegate': 'String'},
    }
    rates = {
        'Penman': '(((coefficient_light*Delta)/(Delta+psychrometric_constant))*Er)'
                  '+((psychrometric_constant/(psychrometric_constant+Delta))*Ea)',
        'Priestley-Taylor': '1.3*(((coefficient_light*Delta)/(Delta+psychrometric_constant))*Er)',
        'Aerodynamic': 'Ea',
    }
    out = {}
    for model, r in rates.items():
        d = {'type': 'source', 'typecategory': 'Evapotranspiration',
             'description': 'GIFMod %s evapotranspiration' % model,
             'icon': {'filename': 'GIFMod_ET.png'}}
        d.update(json.loads(json.dumps(common)))
        d['rate'] = expression('Rate per unit area (m/day, negative = loss)', '0-((%s)*86400)' % r)
        out['GIFMod_ET_' + model.replace('-', '_')] = d
    d = {'type': 'source', 'typecategory': 'Evapotranspiration',
         'description': 'GIFMod time-series evapotranspiration', 'icon': {'filename': 'GIFMod_ET.png'},
         'name': common['name'], 'coefficient': common['coefficient'],
         'time_series': ts('Evapotranspiration rate (m/day)'),
         'rate': expression('Rate per unit area (m/day, negative = loss)', '0-time_series')}
    out['GIFMod_ET_Time_Series'] = d
    return out


def prescribed_link():
    return {'type': 'link', 'typecategory': 'Connectors',
            'description': 'GIFMod prescribed-flow connector', 'icon': {'filename': 'GIFMod_connector.png'},
            'prescribed_flow': ts('Prescribed flow time series', 'm~^3/day'),
            'area': value('Interface / cross-sectional area', 0, 'm~^2', out=True),
            'length': value('Length (d)', 1, 'm'),
            'flow': {'type': 'expression', 'description': 'Flow (Q)', 'expression': 'prescribed_flow',
                     'ask_user': 'false', 'includeinoutput': 'true', 'unit': 'm~^3/day', 'applylimit': 'true'},
            'color': {'type': 'string', 'default': '0,0,0'},
            'gifmod_formula': {'type': 'string', 'default': '', 'ask_user': 'false'}}


def generate(F):
    out = {}
    report = []
    out.update(et_sources())
    out['GIFMod_Prescribed_flow_connector'] = prescribed_link()
    for b in BLOCKS:
        out['GIFMod_' + b] = make_block(b, F)
    pairs = set(F['flow']) | set(F['flow2'])
    for (a, b) in sorted(pairs):
        if a not in BLOCKS or b not in BLOCKS:
            report.append('skipped pair %s-%s (block type not yet supported)' % (a, b))
            continue
        vap = F['vapor'].get((a, b), '').strip() == '1'
        var_area = F['const_area'].get((a, b), '1').strip() == '0'
        for kind, suffix, label in (('flow', '', 'source bottom at or above destination'),
                                    ('flow2', '_up', 'source bottom below destination')):
            # GIFMod copies formulasQ2 from the still empty formulasQ, so a
            # missing flow2 line means no flow.
            expr = F[kind].get((a, b), '0' if kind == 'flow2' else None)
            if expr is None:
                expr = '0'
            if vap:
                expr = expr + '+' + F['connector']['Vapor']
            variants = [('', None)]
            if var_area:
                variants.append(('_va', F['area'].get((a, b), '(s[2]+e[2])/2')))
            for vs, aexpr in variants:
                name = 'GIFMod_%s_%s%s%s' % (a, b, suffix, vs)
                try:
                    out[name] = make_link(name, 'GIFMod %s to %s connector (%s%s)' % (
                        a, b, label, ', area varies with water level' if aexpr else ''),
                        expr, a, b, aexpr)
                except gexpr.Unsupported as e:
                    report.append('skipped %s: %s' % (name, e))
    for gtype, fname in CONNECTOR_TYPES.items():
        name = 'GIFMod_%s_connector' % gtype.replace(' ', '_')
        try:
            out[name] = make_link(name, 'GIFMod %s connector' % gtype, F['connector'][fname],
                                  pipe=(gtype == 'Pipe'))
        except gexpr.Unsupported as e:
            report.append('skipped %s: %s' % (name, e))
    return out, report


if __name__ == '__main__':
    F = formulas.load(sys.argv[1])
    out, report = generate(F)
    json.dump(out, open(sys.argv[2], 'w'), indent=1)
    print('%d types written' % len(out))
    for r in report:
        print(r)
