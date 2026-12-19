"""Compare GIFMod water-quality output with OHQ output of the translated model.

compare_wq.py <legacy dir> <OHQ output.txt>
The legacy dir holds wq_output_<experiment>.txt (constituents) and
prtcl_output_<experiment>.txt (particles). Legacy columns are
  <constituent>_<block>_aq / _sorbed / _<particle>_<phase>   (constituents)
  C_<block>_<particle>_<phase>                               (particles)
and constituents bound to particles are reported per particle mass (CG); the
OHQ model holds them per phase capacity (G * CG).
"""
import glob
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from compare import read_pairs, interp  # noqa: E402

GREEK = {'α': 'alpha', 'β': 'beta', 'γ': 'gamma', 'δ': 'delta', 'ε': 'epsilon', 'θ': 'theta', 'λ': 'lambda',
         'μ': 'mu', 'ν': 'nu', 'π': 'pi', 'ρ': 'rho', 'σ': 'sigma', 'τ': 'tau', 'φ': 'phi', 'ω': 'omega'}


def ohq_name(n):
    for k, v in GREEK.items():
        n = n.replace(k, v)
    out = ''.join(c if (c.isalnum() and ord(c) < 128) or c == '_' else '_' for c in n)
    return 'c_' + out if not out or out[0].isdigit() else out


def clean(n):
    return n.replace(',', ' ').replace(';', ' ').replace('=', '-')


def main():
    legacy_dir, ohq = sys.argv[1], sys.argv[2]
    exp = sys.argv[3] if len(sys.argv) > 3 else 'experiment1'
    o = read_pairs(ohq)
    blocks = sorted({k.split('_Storage')[0] for k in o if k.endswith('_Storage')}, key=len, reverse=True)
    g = {}
    for f in glob.glob(os.path.join(legacy_dir, f'wq_output_{exp}.txt')) + \
            glob.glob(os.path.join(legacy_dir, f'prtcl_output_{exp}.txt')):
        g.update(read_pairs(f))
    pairs = []   # (legacy name, OHQ series, legacy particle series to multiply by or None)
    for name in g:
        for b in blocks:
            mid = f'_{b}_'
            if name.startswith('C' + mid):          # particle phase
                rest = name[len('C' + mid):]
                p, ph = rest.rsplit('_', 1) if rest.count('_') else (rest, '')
                if ph == 'attached' and (p.endswith('_ir') or p.endswith('_r')):
                    p, ph = p.rsplit('_', 1)[0], p.rsplit('_', 1)[1] + '_' + ph
                pairs.append((name, f'{b}_{ohq_name(p)}_{ph}:concentration', None))
                break
            if mid in name or name.endswith(f'_{b}_aq') or name.endswith(f'_{b}_sorbed'):
                i = name.find(mid)
                if i < 0:
                    continue
                c, rest = ohq_name(name[:i]), name[i + len(mid):]
                if rest == 'aq':
                    pairs.append((name, f'{b}_{c}:concentration', None))
                elif rest == 'sorbed':
                    pairs.append((name, f'{b}_{c}_sorbed:concentration', None))
                else:
                    p, ph = rest.rsplit('_', 1)
                    if ph == 'attached' and (p.endswith('_ir') or p.endswith('_r')):
                        p, ph = p.rsplit('_', 1)[0], p.rsplit('_', 1)[1] + '_' + ph
                    pairs.append((name, f'{b}_{c}_{ohq_name(p)}_{ph}:concentration', f'C_{b}_{p}_{ph}'))
                break
    rows = []
    for name, target, scale_by in pairs:
        ts = g[name]
        if ts and target not in o and max(abs(y) for _, y in ts) == 0:
            continue   # a phase the model never fills
        if not ts or target not in o:
            rows.append((None, None, name, target))
            continue
        if scale_by:
            if scale_by not in g:
                rows.append((None, None, name, target))
                continue
            ts = [(t, y * interp(g[scale_by], t)) for t, y in ts]
        t0 = ts[0][0]
        pts = [(t, y) for t, y in ts if t > t0 + 0.0201] or ts
        diffs = [interp(o[target], t) - y for t, y in pts]
        scale = max(abs(y) for _, y in pts)
        rows.append((diffs, scale, name, target))
    top = max([r[1] for r in rows if r[1]] or [1.0])
    out = []
    for diffs, scale, name, target in rows:
        if diffs is None:
            out.append((float('inf'), float('inf'), name + ' (no OHQ series ' + target + ')'))
            continue
        s = max(scale, top * 1e-3) or 1.0   # ignore series that are tiny for this model
        nrmse = (sum(d * d for d in diffs) / len(diffs)) ** 0.5 / s
        out.append((nrmse, max(abs(d) for d in diffs) / s, name))
    out.sort(reverse=True)
    print('%-60s %10s %10s' % ('series', 'NRMSE', 'max/scale'))
    for nrmse, mx, name in out:
        print('%-60s %10.2e %10.2e' % (name, nrmse, mx))


if __name__ == '__main__':
    main()
