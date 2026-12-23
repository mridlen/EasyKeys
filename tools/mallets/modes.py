"""Measures struck bars, bells, tines and pans: which overtones each has, how loud, and how long they last.

modes.py <folder of recordings named by note> [<pattern>] [<octaves to add to the names>]
Prints for every recording the loudest modes as ratio:level dB:seconds to fall by 60 dB."""
import sys, os, re, subprocess
import numpy as np
from multiprocessing import Pool
SR = 48000
PC = dict(c=0, d=2, e=4, f=5, g=7, a=9, b=11)
db = lambda x: 20 * np.log10(np.maximum(x, 1e-9))

def load(p):
    r = subprocess.run(['ffmpeg', '-v', 'error', '-i', p, '-f', 'f32le', '-ac', '1', '-ar', str(SR), '-'], capture_output=True).stdout
    x = np.frombuffer(r, '<f4').astype(float); e = np.abs(x[:len(x) // 48 * 48].reshape(-1, 48)).max(1); on = int(np.argmax(e > e.max() * .1)) * 48
    return x[max(0, on - 48):][:6 * SR]

def note(n):
    m = re.search(r'(?:^|[_ .-])([A-Ga-g])([#sb]?)(-?\d)(?=[_ .-]|[pmf]+$|$)', os.path.splitext(n)[0])
    return PC[m[1].lower()] + {'': 0, '#': 1, 's': 1, 'b': -1}[m[2]] + 12 * int(m[3]) + 12 if m else None

def job(a):
    p, k = a; x = load(p)
    if len(x) < SR // 5: return None
    f1 = 440 * 2 ** ((k - 69) / 12); N = min(len(x), 1 << 15); S = np.abs(np.fft.rfft(x[:N] * np.exp(-np.arange(N) / N * 4), 1 << 17)); df = SR / (1 << 17)
    lo, w = int(f1 * .4 / df), int(max(20., f1 * .12) / df); got = []; T = S.copy(); T[:lo] = 0; T[int(16000 / df):] = 0
    for _ in range(9):
        i = int(np.argmax(T))
        if T[i] < S.max() * 1e-3: break
        got.append(i * df); T[max(0, i - w):i + w] = 0
    L = int(SR * max(.02, 4 / f1)); st = np.arange(0, len(x) - L, L // 2); win = np.hanning(L); win /= win.sum() / 2; out = []
    for f in sorted(got):
        k_ = np.exp(-2j * np.pi * f * np.arange(L) / SR) * win; ly = db(np.array([abs(k_ @ x[s:s + L]) for s in st])); t = (st + L / 2) / SR
        i0 = int(np.argmax(ly[:max(3, len(ly) // 3)])); end = i0 + 1
        while end < len(ly) and ly[end] > max(ly[i0] - 40, np.median(ly[-5:]) + 6): end += 1
        if end - i0 < 3: out.append((f / f1, ly[i0], .02)); continue
        g = np.polyfit(t[i0:end], ly[i0:end], 1); out.append((f / f1, np.polyval(g, 0), min(99, -60 / min(g[0], -.6))))
    m = max(o[1] for o in out); return k, os.path.basename(p), db(np.abs(x).max()), [(r, l - m, s) for r, l, s in out]

if __name__ == '__main__':
    d, pat, octs = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else '.', int(sys.argv[3]) if len(sys.argv) > 3 else 0
    jobs = sorted((note(f) + 12 * octs, f'{d}/{f}') for f in os.listdir(d) if re.search(pat, f) and note(f) is not None)
    with Pool(2) as p:
        for r in p.map(job, [(b, a) for a, b in jobs]):
            if r: print(r[0], r[1][:26], '%.0f' % r[2], ' '.join('%.2f:%.0f:%.1f' % m for m in r[3]))
