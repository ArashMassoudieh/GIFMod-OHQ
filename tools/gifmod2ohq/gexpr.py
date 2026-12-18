"""Parse GIFMod (CStringOP) expressions with GIFMod's exact semantics and emit
equivalent OpenHydroQual expressions.

GIFMod semantics reproduced here (src/GUI/StringOP.cpp, Connection.cpp, MBBlock.cpp):
  * no operator precedence: a group is evaluated strictly left to right;
  * a group with as many operators as terms starts with a sign;
  * "-a^b" (two terms, two operators, last one ^) is a signed power;
  * function arguments are separated by ':';
  * numbers are digits and '.', nothing else;
  * _frs[(...)] / _fas[(...)] are tabulated versions of the inner expression;
  * 0/0 evaluates to 0.
The emitted OHQ expression is fully parenthesised so OHQ's precedence rules
never apply.
"""

OPS = {'+': 0, '-': 1, '*': 2, '/': 3, '^': 4, ':': 5}
FUNCS = ['exp', 'hsd', 'min', 'max', 'lne', 'lnt', 'sgm', 'pos', 'sq1', 'sqr',
         'frs', 'fas', 'ply', 'mon', 'sq2', 'abs', 'sqs', 'mo1', 'sig', 'toy']


class Term:
    """Mirror of CStringOP: either a leaf or a group of terms and operators."""

    def __init__(self):
        self.terms = []
        self.ops = []
        self.kind = 'group'      # group | const | code
        self.value = None        # const value
        self.ref = None          # ('f'|'s'|'e'|'c'|'g'|'k'|'a', text)
        self.func = None         # function name if this group is a function

    def __repr__(self):
        if self.kind == 'const':
            return repr(self.value)
        if self.kind == 'code':
            return '%s[%s]' % self.ref
        return '%s%s' % (('_' + self.func) if self.func else '', list(zip(self.ops, self.terms)))


def _isnum(ch):
    return ch.isdigit() or ch == '.'


def parse(S):
    """Replicates CStringOP::CStringOP(string)."""
    t = Term()
    i = 0
    n = len(S)
    while i < n:
        ch = S[i]
        if ch in OPS:
            t.ops.append(OPS[ch])
        if ch == '(':
            cnt = 1
            for j in range(i + 1, n):
                if S[j] == '(':
                    cnt += 1
                elif S[j] == ')':
                    cnt -= 1
                    if cnt == 0:
                        t.terms.append(parse(S[i + 1:j]))
                        i = j
                        break
            ch = S[i]
        if ch == '_':
            name = S[i + 1:i + 4]
            fn = name if name in FUNCS else None
            cnt = 0
            for j in range(i + 4, n):
                if S[j] == '(':
                    cnt += 1
                elif S[j] == ')':
                    cnt -= 1
                    if cnt == 0:
                        sub = parse(S[i + 5:j])
                        sub.func = fn or ('?' + name)
                        t.terms.append(sub)
                        i = j
                        break
            ch = S[i]
        if _isnum(ch):
            j = i + 1
            while j < n and _isnum(S[j]):
                j += 1
            c = Term()
            c.kind = 'const'
            c.value = float(S[i:j])
            t.terms.append(c)
            i = j - 1
            ch = S[i]
        if ch in 'kcgseaf':
            j = S.index(']', i + 1)
            c = Term()
            c.kind = 'code'
            c.ref = (ch, S[i + 2:j])
            t.terms.append(c)
            i = j
        i += 1
    return t


class Unsupported(Exception):
    pass


def num(v):
    s = ('%.12f' % v).rstrip('0').rstrip('.')
    return s if s else '0'


def exact(v):
    """Fixed-point text with ~15 significant digits, never exponent notation
    (OHQ's parser reads 'e' as a name). Negative values come out as (0-x)."""
    import math
    if v == 0 or not math.isfinite(v):
        return '0'
    a = abs(v)
    dec = max(0, 15 - int(math.floor(math.log10(a))) - 1)
    s = ('%.*f' % (min(dec, 40), a))
    if '.' in s:
        s = s.rstrip('0').rstrip('.')
    if s in ('', '0'):
        return '0'
    return s if v > 0 else '(0-%s)' % s


def smoothed_table(fun, lo, hi, n=100):
    """GIFMod CFunction: n steps from lo to hi (accumulated like the C++ loop),
    5-point moving average (CTimeSeries::MA_smooth(2))."""
    xs, x = [], lo
    while x <= hi:
        xs.append(x)
        x += (hi - lo) / n
    ys = []
    for x in xs:
        try:
            y = fun(x)
        except (ValueError, ZeroDivisionError, OverflowError):
            y = float('nan')
        ys.append(y)
    sm = []
    for i in range(len(ys)):
        k = min(2, i, len(ys) - i - 1)
        sm.append(sum(ys[i - k:i + k + 1]) / (1 + 2 * k))
    return xs, sm


def ramp_expression(var, xs, ys):
    """Piecewise-linear interpolation of (xs, ys), held constant outside the
    range, written as a sum of ramps."""
    import math
    if any(not math.isfinite(y) for y in ys):
        raise Unsupported('lookup table has undefined values')
    sl = [(ys[i + 1] - ys[i]) / (xs[i + 1] - xs[i]) for i in range(len(xs) - 1)]
    v = '_min(_max(%s;%s);%s)' % (var, exact(xs[0]), exact(xs[-1]))
    e = '(%s+(%s*(%s-%s)))' % (exact(ys[0]), exact(sl[0]), v, exact(xs[0]))
    for i in range(1, len(sl)):
        d = sl[i] - sl[i - 1]
        if abs(d) > 1e-12 * max(1.0, abs(sl[i])):
            e = '(%s+(%s*_pos((%s-%s))))' % (e, exact(d), v, exact(xs[i]))
    return e


class Emitter:
    """mapper(kind, text) -> OHQ expression string for a code reference.
    kind is 'f', 's' or 'e'; text is the index inside the brackets."""

    def __init__(self, mapper, context='link', frs_handler=None):
        self.mapper = mapper
        self.context = context  # 'link' or 'block' (sq2 differs)
        self.frs_handler = frs_handler  # optional: inner Term -> OHQ string

    def emit(self, t):
        if t.func:
            return self._func(t)
        return self._group(t)

    def _leaf(self, t):
        if t.kind == 'const':
            return num(t.value)
        if t.kind == 'code':
            return '(' + self.mapper(*t.ref) + ')'
        return self.emit(t)

    def _bin(self, a, op, b):
        if op == 0:
            return '(%s+%s)' % (a, b)
        if op == 1:
            return '(%s-%s)' % (a, b)
        if op == 2:
            return '(%s*%s)' % (a, b)
        if op == 3:
            return '(%s/%s)' % (a, b)
        if op == 4:
            # GIFMod: pow(a,b). OHQ '^' is pow(Pos(a),b): equal for a>=0.
            return '(%s^%s)' % (a, b)
        raise Unsupported('operator %d' % op)

    def _group(self, t):
        nt, no = len(t.terms), len(t.ops)
        T = [self._leaf(x) for x in t.terms]
        if nt == 1 and no == 0:
            return T[0]
        if nt == 1 and no == 1:
            return T[0] if t.ops[0] == 0 else '(0-%s)' % T[0]
        if nt == 2 and no == 1:
            if t.ops[0] == 5:
                raise Unsupported('bare argument list outside a function')
            return self._bin(T[0], t.ops[0], T[1])
        if nt == 2 and no == 2:
            s = T[0] if t.ops[0] == 0 else '(0-%s)' % T[0]
            if t.ops[1] == 4:   # signed power pow(|s|,b)*|s|/s
                return '(_sgn(%s)*(_abs(%s)^%s))' % (s, s, T[1])
            return self._bin(s, t.ops[1], T[1])
        if nt > 2 and no == nt - 1:
            out = T[0]
            for j in range(1, nt):
                out = self._bin(out, t.ops[j - 1], T[j])
            return out
        if nt > 2 and no == nt:
            out = T[0] if t.ops[0] == 0 else '(0-%s)' % T[0]
            for j in range(1, nt):
                out = self._bin(out, t.ops[j], T[j])
            return out
        if nt == 0:
            return '0'
        raise Unsupported('group with %d terms and %d operators' % (nt, no))

    def _args(self, t):
        if len(t.terms) < 2:
            raise Unsupported('function %s needs two arguments' % t.func)
        return self._leaf(t.terms[0]), self._leaf(t.terms[1])

    def _func(self, t):
        f = t.func
        if f in ('min', 'max'):
            a, b = self._args(t)
            return '_%s(%s;%s)' % (f, a, b)
        if f == 'mon':
            a, b = self._args(t)
            return '(_pos(%s)/(_pos(%s)+%s))' % (a, a, b)
        if f == 'mo1':
            a, b = self._args(t)
            m1 = '(_pos(%s)/(_pos(%s)+%s))' % (a, a, b)
            m2 = '(_pos((0-%s))/(_pos((0-%s))+%s))' % (a, a, b)
            return '((%s*%s)+(%s*%s))' % (m1, a, m2, a)
        if f == 'sq1':
            a, b = self._args(t)
            return '((0.5/%s)*((%s*%s)+_sqr((((%s*%s)^2)+1))))' % (b, a, b, a, b)
        if f == 'sq2':
            a, b = self._args(t)
            ex = '(((0.5*%s)+%s)/(%s+%s))' % (a, b, a, b)
            if self.context == 'block':
                return '(%s^%s)' % (a, ex)
            return '(_sgn(%s)*(_abs(%s)^%s))' % (a, a, ex)
        if f in ('frs', 'fas'):
            # Tabulated in GIFMod; by default the inner expression is evaluated directly.
            inner = Term()
            inner.terms, inner.ops = t.terms, t.ops
            if self.frs_handler and f == 'frs':
                return self.frs_handler(inner)
            return self._group(inner)
        inner = Term()
        inner.terms, inner.ops = t.terms, t.ops
        x = self._group(inner)
        if f == 'exp':
            return '_exp(%s)' % x
        if f == 'hsd':   # GIFMod: 1 if x>0 else 0; OHQ _hsd: 1 if x>=0
            return '(1-_hsd((0-%s)))' % x
        if f == 'lne':
            return '_log(%s)' % x
        if f == 'lnt':
            return '(_log(%s)/2.302585092994)' % x
        if f == 'sgm':
            return '(1/(1+_exp((0-%s))))' % x
        if f == 'pos':
            return '_pos(%s)' % x
        if f == 'sqr':
            return '_sqr(%s)' % x
        if f == 'abs':
            return '_abs(%s)' % x
        if f == 'sqs':
            return '(_sgn(%s)*_sqr(_abs(%s)))' % (x, x)
        if f == 'ply':
            c = '_min(_pos(%s);1)' % x
            poly = ('((((0-2.0255)*(%s^4))+(1.9813*(%s^3)))+((1.0318*(%s^2))+(0.0388*%s)))'
                    % (c, c, c, c))
            gt1 = '(1-_hsd((1-%s)))' % x
            return '(%s+((1-1.0264)*%s))' % (poly, gt1)
        raise Unsupported('function _%s' % f)


# ---------------------------------------------------------------------------
# Reference evaluator with GIFMod semantics, used to test the emitter.

def gifmod_eval(t, val, context='link'):
    import math

    def sgn(x):
        return (x > 0) - (x < 0)

    def mon(x, y):
        d = 0.5 * (x + abs(x))
        return d / (d + y)

    def leaf(x):
        if x.kind == 'const':
            return x.value
        if x.kind == 'code':
            return val(*x.ref)
        return gifmod_eval(x, val, context)

    def binop(a, op, b, fold=False):
        if op == 0:
            return a + b
        if op == 1:
            return a - b
        if op == 2:
            return a * b
        if op == 3:
            return 0.0 if (a == 0 and b == 0) else a / b
        if op == 4:
            return math.pow(a, b)
        return 0.0

    f = t.func
    if f in ('min', 'max', 'mon', 'mo1', 'sq1', 'sq2'):
        a, b = leaf(t.terms[0]), leaf(t.terms[1])
        if f == 'min':
            return min(a, b)
        if f == 'max':
            return max(a, b)
        if f == 'mon':
            return mon(a, b)
        if f == 'mo1':
            return mon(a, b) * a + mon(-a, b) * a
        if f == 'sq1':
            return 0.5 / b * (a * b + math.sqrt((a * b) ** 2 + 1))
        if f == 'sq2':
            if context == 'block':
                return math.pow(a, (0.5 * a + b) / (a + b))
            return sgn(a) * math.pow(abs(a), (0.5 * a + b) / (a + b))
    nt, no = len(t.terms), len(t.ops)
    out = 0.0
    if nt == 1 and no == 0:
        out = leaf(t.terms[0])
    elif nt == 1 and no == 1:
        out = leaf(t.terms[0]) * (1 if t.ops[0] == 0 else -1)
    elif nt == 2 and no == 1:
        out = binop(leaf(t.terms[0]), t.ops[0], leaf(t.terms[1]))
    elif nt == 2 and no == 2:
        s = leaf(t.terms[0]) * (1 if t.ops[0] == 0 else -1)
        if t.ops[1] == 4:
            out = math.pow(abs(s), leaf(t.terms[1])) * abs(s) / s
        elif t.ops[1] == 3:
            out = s / leaf(t.terms[1])
        else:
            out = binop(s, t.ops[1], leaf(t.terms[1]))
    elif nt > 2 and no == nt - 1:
        out = leaf(t.terms[0])
        for j in range(1, nt):
            out = binop(out, t.ops[j - 1], leaf(t.terms[j]))
    elif nt > 2 and no == nt:
        out = leaf(t.terms[0]) * (1 if t.ops[0] == 0 else -1)
        for j in range(1, nt):
            b = leaf(t.terms[j])
            op = t.ops[j]
            out = out / b if op == 3 else binop(out, op, b)
    if f == 'exp':
        return math.exp(out)
    if f == 'hsd':
        return 1.0 if out > 0 else 0.0
    if f == 'lne':
        return math.log(out)
    if f == 'lnt':
        return math.log10(out)
    if f == 'sgm':
        return 1 / (1 + math.exp(-out))
    if f == 'pos':
        return 0.5 * (abs(out) + out)
    if f == 'sqr':
        return math.sqrt(out)
    if f == 'abs':
        return abs(out)
    if f == 'sqs':
        return out / abs(out) * math.sqrt(abs(out)) if out != 0 else 0.0
    if f == 'ply':
        x = out
        return 0 if x < 0 else (1 if x > 1 else -2.0255 * x ** 4 + 1.9813 * x ** 3 + 1.0318 * x ** 2 + 0.0388 * x)
    return out
