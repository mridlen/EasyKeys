"""Turns what measure.py found into src/instruments/HeldTable.h: for each instrument what its source gives (lips, reed, jet or
bow: every partial, at three heights, softly and strongly), what its bell or body does to it (a curve over frequency), and
the breath or bow noise in octaves.   table.py <folder of .pkl> <HeldTable.h>
Prints how far this is from the recordings, in dB, for partials that can be heard."""
import sys, pickle, glob
import numpy as np
NODES = np.array([1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 16, 20, 28, 40, 60, 80.])       # partials
HZ = 55 * 2 ** (np.arange(26) / 3)                                                 # the body's curve
OCT = 125 * 2. ** np.arange(8)                                                      # noise
FROM = dict(trumpet=['trumpet', 'trumpet-vib'], harmon=['trumpet-harmon'], straight=['trumpet-straight'], horn=['horn'], stopped=['horn-mute'],
            trombone=['trombone', 'trombone-vib'], tuba=['tuba'], flute=['flute', 'flute-vib', 'piccolo'], recorder=['recorder-s', 'recorder-a'], clarinet=['clarinet'],
            oboe=['oboe', 'oboe-vib'], bassoon=['bassoon'], soprano=['saxello'], tenor=['tenor'], violin=['violin'], violins=['violins'], viola=['violas'], cello=['cellos'], bass=['bass'])
db = lambda x: 20 * np.log10(np.maximum(x, 1e-9))

def hats(x, at):
    """How much of each node a value between them takes."""
    w = np.zeros(len(at)); x = min(max(x, at[0]), at[-1]); i = min(int(np.searchsorted(at, x, 'right')) - 1, len(at) - 2); f = (x - at[i]) / (at[i + 1] - at[i]); w[i], w[i + 1] = 1 - f, f; return w

def fit(rows):
    keys = np.array([r['key'] for r in rows]); lo, hi = np.percentile(keys, [3, 97]); heights = np.array([lo, (lo + hi) / 2, hi]); N, B = len(NODES), len(HZ)
    order = {}
    for r in rows: order.setdefault(r['folder'], set()).add(r['strength'])
    rank = lambda r: (lambda s: .6 if len(s) < 2 else s.index(r['strength']) / (len(s) - 1))(sorted(order[r['folder']], key=lambda s: ['', 'p', 'v1', 'v2', 'mf', 'f', 'v3', 'v4', 'v5'].index(s)))
    size = 3 * N + N + 2 + B + len(rows); A, y, w, info = [], [], [], []
    for j, r in enumerate(rows):
        t = rank(r) - .6; h = hats(r['key'], heights); lv = db(r['level'] / r['loud'])
        for n in range(1, len(lv) + 1):
            f = n * r['f0']
            if lv[n - 1] < -68 or n > 80 or f > 17000: continue
            a = np.zeros(size); p = hats(np.log(n), np.log(NODES))
            for k in range(3): a[k * N:(k + 1) * N] = h[k] * p
            a[3 * N:4 * N] = t * p
            if n > 8: s = 1 if n % 2 == 0 else -1; a[4 * N] = s * h[0]; a[4 * N + 1] = s * h[1]
            a[4 * N + 2:4 * N + 2 + B] = hats(np.log(f), np.log(HZ)); a[4 * N + 2 + B + j] = 1
            A.append(a); y.append(max(lv[n - 1], -60)); w.append(10 ** (max(lv[n - 1], -45) / 40) / np.sqrt(1 + n / 6)); info.append((j, n))
    A, y, w = np.array(A), np.array(y), np.array(w); R = []
    def reg(pairs, s): a = np.zeros(size); [a.__setitem__(i, v * s) for i, v in pairs]; R.append(a)
    for b in range(1, B - 1): i = 4 * N + 2 + b; reg([(i - 1, 1), (i, -2), (i + 1, 1)], .30)
    for b in range(B): reg([(4 * N + 2 + b, 1)], .06)
    for n in range(N):
        reg([(n, 1), (N + n, -2), (2 * N + n, 1)], .15); reg([(n, 1), (2 * N + n, -1)], .05); reg([(3 * N + n, 1)], .12)
        if n: reg([(3 * N + n, 1), (3 * N + n - 1, -1)], .3)
        if n > 6: [reg([(k * N + n, 1), (k * N + n - 1, -1)], .06) for k in range(3)]
    reg([(4 * N, 1)], .5); reg([(4 * N + 1, 1)], .5)
    for j in range(len(rows)): reg([(4 * N + 2 + B + j, 1)], .02)
    z = np.linalg.lstsq(np.vstack([A * w[:, None], np.array(R)]), np.concatenate([y * w, np.zeros(len(R))]), rcond=None)[0]
    e = np.abs(A @ z - y); loud = y > -30
    S = z[:3 * N].reshape(3, N); S = S - S.mean() ; noise = []
    for r in rows:
        v = r['noise'] / r['loud']; from_ = 125 * 2 ** (np.arange(15) / 2); q = [np.interp(np.log(c), np.log(from_[~np.isnan(v)]), db(v[~np.isnan(v)])) for c in OCT]; noise.append(q)
    noise = np.array(noise); t = np.array([rank(r) for r in rows]); soft, strong = np.median(noise[t <= .5], 0) if (t <= .5).any() else np.median(noise, 0), np.median(noise[t > .5], 0)
    return dict(heights=heights, S=S, D=z[3 * N:4 * N], even=z[4 * N:4 * N + 2], body=z[4 * N + 2:4 * N + 2 + B], soft=soft, strong=strong, off=(np.median(e[loud]), np.sqrt(np.average(e[loud] ** 2)), np.median(e)),
                rise=np.nanmedian([r['rise'] for r in rows], 0), shake=np.median([r['shake'] for r in rows]), rate=np.median([r['rate'] for r in rows]))

if __name__ == '__main__':
    rows = {}
    for p in glob.glob(sys.argv[1] + '/w-*.pkl'):
        for r in pickle.load(open(p, 'rb')): rows[r['file']] = r
    rows = list(rows.values()); out = {}
    for name, folders in FROM.items():
        mine = [r for r in rows if r['folder'] in folders]
        out[name] = q = fit(mine)
        print('%-9s %3d notes %3d-%3d | off by %.1f dB typically, %.1f rms; %.1f with the quiet ones | rise %s, shakes %.0f ct at %.1f Hz' % (name, len(mine), *q['heights'][[0, 2]], *q['off'], ' '.join('%.2f' % v for v in q['rise']), q['shake'], q['rate']))
    row = lambda v: '{ ' + ', '.join('%.1ff' % x for x in v) + ' }'
    text = '#pragma once\n\n// Made by tools/held/table.py from recordings (see CREDITS.md): numbers only, no sound. Not to be edited by hand.\n\nnamespace ek::held\n{\n\n'
    text += 'inline constexpr int numNodes = %d, numBody = %d, numNoise = %d;\ninline constexpr float nodes[numNodes] %s;\n' % (len(NODES), len(HZ), len(OCT), row(NODES))
    text += '''inline constexpr float bodyFrom = 55.0f, bodyPerOctave = 3.0f, noiseFrom = 125.0f;

/** What one instrument was measured to do, all in dB. */
struct Measured
{
    const char* name;
    float heights[3];                 // the keys that the next three are for
    float source[3][numNodes];        // each partial as the lips, reed, jet or bow give it
    float stronger[numNodes];         // and what the loudest breath adds against the softest
    float even[2];                    // the even partials above the eighth against the odd ones, low and in the middle
    float body[numBody];              // what the bell or body does, by frequency
    float softNoise[numNoise], strongNoise[numNoise]; // per root hertz against the whole tone, in octaves
};

inline constexpr Measured measured[] {
'''
    for name, q in out.items():
        text += '    { "%s", %s,\n      { %s },\n      %s, %s,\n      %s,\n      %s, %s },\n' % (name, row(q['heights']), ',\n        '.join(row(s) for s in q['S']), row(q['D']), row(q['even']), row(q['body']), row(q['soft']), row(q['strong']))
    open(sys.argv[2], 'w').write(text + '};\n\n} // namespace ek::held\n')
