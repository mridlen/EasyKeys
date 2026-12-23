"""How far a tine or reed swings in front of its pickup, and how far off its middle it rests, from the harmonics it gives.

pickup.py <tine|reed> <folder> <pattern>
A tine: the pickup hears the rate of change of a bell-shaped field, 1 / (1 + y^2). A reed swings through a slot in a charged plate: y / (1 + y^2).
Prints key, swing and rest (in widths of the field) 0.1 s and 0.7 s after the strike, how well they fit, and the decay."""
import sys, os, re
import numpy as np
from multiprocessing import Pool
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'mallets'))
from modes import load, note, db, SR
T = np.arange(256) / 256 * 2 * np.pi

def model(kind, a, o, n=8):
    y = o + a * np.sin(T); w = 1 / (1 + y * y) if kind == 'tine' else y / (1 + y * y)
    h = np.abs(np.fft.rfft(w))[1:n + 1]
    return db(h * np.arange(1, n + 1) if kind == 'tine' else h)

GRID = {k: [(a, o, model(k, a, o)) for a in np.geomspace(.01, 3 if k == 'tine' else 6, 60) for o in np.linspace(0, 1.6, 33)] for k in ('tine', 'reed')}

def job(j):
    kind, p, k = j; x = load(p); f1 = 440 * 2 ** ((k - 69) / 12); L = int(SR * max(.05, 6 / f1)); win = np.hanning(L); win /= win.sum() / 2
    S = np.abs(np.fft.rfft(x[:SR // 2] * np.hanning(len(x[:SR // 2])), 1 << 17)); f = np.fft.rfftfreq(1 << 17, 1 / SR)
    i = (f > f1 * .96) & (f < f1 * 1.04); f1 = f[i][np.argmax(S[i])]; n = min(8, int(9000 / f1))
    at = lambda t: db(np.array([abs((np.exp(-2j * np.pi * f1 * h * np.arange(L) / SR) * win) @ x[int(t * SR):][:L]) for h in range(1, n + 1)]))
    r = []
    for t in (.1, .7):
        if len(x) < (t + .1) * SR + L: break
        m = at(t); w = 1 / np.arange(1, n + 1) ** .5; best = None
        for a, o, g in GRID[kind]:
            d = m - g[:n]; c = (d * w).sum() / w.sum(); e = np.sqrt(((d - c) ** 2 * w).sum() / w.sum())
            if best is None or e < best[0]: best = (e, a, o, c)
        r.append(best + (m,))
    return k, os.path.basename(p), r

if __name__ == '__main__':
    kind, d, pat = sys.argv[1:]
    jobs = sorted(((kind, f'{d}/{f}', note(f)) for f in os.listdir(d) if re.search(pat, f) and note(f) is not None), key=lambda j: (j[2], j[1]))
    with Pool(2) as p:
        for k, name, r in p.map(job, jobs): print(k, name[:18], ' | '.join('a%.2f o%.2f (%.1f dB) lv%.0f  %s' % (b[1], b[2], b[0], b[4][0], ' '.join('%.0f' % (v - b[4].max()) for v in b[4])) for b in r))
