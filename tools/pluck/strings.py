"""Measures plucked strings: how loud each partial is after the pluck, how fast it dies, how stiff the string is.

strings.py measure <out.pkl> <strength:pattern> ... <folder>   a folder of recordings named by note, such as a2_f_rr1.wav
strings.py show <a.pkl> [<b.pkl>]                              what was found, next to a second one if given
The pattern is a regular expression for the files of one strength. Model renderings are measured in the same way."""
import sys, os, re, subprocess, pickle
import numpy as np
from multiprocessing import Pool
SR = 48000
PC = dict(c=0, d=2, e=4, f=5, g=7, a=9, b=11)
db = lambda x: 10 * np.log10(np.maximum(x, 1e-14))

def load(path):
    r = subprocess.run(['ffmpeg', '-v', 'error', '-i', path, '-f', 'f32le', '-ac', '1', '-ar', str(SR), '-'], capture_output=True).stdout
    x = np.frombuffer(r, '<f4').astype(np.float64)
    e = np.sqrt((x[:len(x) // 48 * 48].reshape(-1, 48) ** 2).mean(1))
    on = int(np.argmax(e > e.max() * .08)) * 48
    return x[max(0, on - 48):][:SR * 9]

def note_of(name):
    m = re.match(r'(?:.*_)?([a-gA-G])([#sb]?)(\d)(?=[_.])', name)
    return PC[m[1].lower()] + {'': 0, '#': 1, 's': 1, 'b': -1}[m[2]] + 12 * int(m[3]) if m else None

def octave(x, k):
    """names differ by an octave from maker to maker: the one whose partials are there"""
    s = x[int(.05 * SR):][:1 << 15]; S = np.abs(np.fft.rfft(s * np.hanning(len(s)), 1 << 17)); f = np.fft.rfftfreq(1 << 17, 1 / SR)
    def score(key):
        f1 = 440 * 2 ** ((key - 69) / 12); t = 0
        for n in range(1, 13):
            w = (f > n * f1 * .985) & (f < n * f1 * 1.015); q = (f > (n - .5) * f1 * .97) & (f < (n - .5) * f1 * 1.03)
            t += np.log(S[w].max() + 1e-9) - np.log(S[q].max() + 1e-9)
        return t
    return max((k, k + 12), key=score)

def track(x, k, most=60):
    f1 = 440 * 2 ** ((k - 69) / 12); N = 1 << 16; s = x[int(.03 * SR):][:N // 2]; S = np.abs(np.fft.rfft(s * np.hanning(len(s)), 2 * N)); df = SR / (2 * N)
    f0, B, ns, fs = f1, 1e-5, [], []
    for n in range(1, most + 1):
        p = n * f0 * np.sqrt(1 + B * n * n)
        if p > 12000: break
        wide = f1 * (.06 if n < 5 else .2); i, j = max(1, int((p - wide) / df)), int((p + wide) / df)
        q = i + int(np.argmax(S[i:j]))
        if S[q] > 5 * np.median(S[int((p - f1 * .45) / df):int((p + f1 * .45) / df)]):
            ns.append(n); fs.append(q * df)
        if len(ns) >= 3:
            nn = np.array(ns, float); y = (np.array(fs) / nn) ** 2; A = np.stack([np.ones_like(nn), nn * nn], 1); W = np.ones(len(nn))
            for _ in range(5):
                c = np.linalg.lstsq(A * W[:, None], y * W, rcond=None)[0]; r = np.abs(A @ c - y) / y; W = nn / nn.max() / (1 + (r / (np.median(r) * 2 + 1e-7)) ** 2)
            if c[0] > 0: f0, B = np.sqrt(c[0]), float(np.clip(c[1] / c[0], 0, 3e-3))
    n = np.arange(1, most + 1); p = n * f0 * np.sqrt(1 + B * n * n)
    return f0, B, p[p < 12000]

def decays(x, fs, f0, secs=5.0):
    """level just after the pluck in dB, and the seconds to fall by 60 dB early and later on"""
    L = int(SR * max(.03, 3.0 / f0)); hop = L // 4; y = x[:int(secs * SR)]; st = np.arange(0, len(y) - L, hop)
    w = np.hanning(L); w /= w.sum() / 2; K = np.exp(-2j * np.pi * np.r_[fs, fs + f0 / 2][:, None] * np.arange(L) / SR) * w
    E = np.stack([np.abs(K @ y[a:a + L]) ** 2 for a in st], 1); t = (st + L / 2) / SR; out = []
    for e, floor in zip(E[:len(fs)], E[len(fs):]):
        ly = db(e); quiet = np.median(db(floor)[-max(4, len(st) // 5):]) + 8
        ok = np.flatnonzero(ly[2:] < quiet); end = ok[0] + 2 if len(ok) else len(ly)
        def fall(a, b):
            i = (t >= a) & (t < b) & (np.arange(len(t)) < end)
            if i.sum() < 4: return np.nan, np.nan
            g = np.polyfit(t[i], ly[i], 1); return -60 / g[0] if g[0] < -.5 else 120., np.polyval(g, 0)
        early, at0 = fall(.04, .5); late, _ = fall(.6, 3.0)
        out.append((at0 if np.isfinite(at0) else ly[:4].max(), early, late))
    return np.array(out)

def job(a):
    path, key = a; x = load(path)
    if len(x) < SR // 2: return None
    k = octave(x, key); f0, B, fs = track(x, k); D = decays(x, fs, f0)
    click = x[:int(.012 * SR)]; e = lambda s: db((s ** 2).mean())
    h = np.fft.rfft(click * np.hanning(len(click)), 4096); f = np.fft.rfftfreq(4096, 1 / SR)
    return dict(key=k, f0=f0, B=B, fs=fs, D=D, rms=e(x[int(.02 * SR):int(.5 * SR)]), peak=np.abs(x).max(), early=x[:SR // 5].astype('f4'))

def measure(out, specs, folder):
    jobs, tags = [], []
    for s in specs:
        name, pat = s.split(':', 1)
        for f in sorted(os.listdir(folder)):
            if re.search(pat, f) and (k := note_of(f)) is not None: jobs.append((f'{folder}/{f}', k)); tags.append((name, f))
    with Pool(3) as p: r = p.map(job, jobs)
    pickle.dump([dict(d, strength=t[0], file=t[1]) for d, t in zip(r, tags) if d], open(out, 'wb')); print(len(jobs), 'recordings')

def table(path):
    """by key and strength, the takes averaged"""
    g = {}
    for d in pickle.load(open(path, 'rb')): g.setdefault((d['strength'], d['key']), []).append(d)
    r = {}
    for k, ds in sorted(g.items()):
        n = min(len(d['fs']) for d in ds); D = np.stack([d['D'][:n] for d in ds])
        with np.errstate(all='ignore'): r[k] = dict(f0=np.median([d['f0'] for d in ds]), B=np.median([d['B'] for d in ds]), fs=ds[0]['fs'][:n], lv=np.nanmean(D[..., 0], 0), early=np.nanmedian(D[..., 1], 0), late=np.nanmedian(D[..., 2], 0), rms=np.mean([d['rms'] for d in ds]))
    return r

if __name__ == '__main__':
    if sys.argv[1] == 'measure': measure(sys.argv[2], sys.argv[3:-1], sys.argv[-1])
    else:
        T = [table(p) for p in sys.argv[2:]]; pick = [0, 1, 2, 3, 4, 6, 8, 11, 15, 20, 27]
        for k in sorted(T[0], key=lambda a: (a[0], a[1])):
            for t in T:
                if k not in t: continue
                d = t[k]; i = [p for p in pick if p < len(d['fs'])]
                print(k[0], k[1], 'c%+.0f B%.1e rms%.0f' % (1200 * np.log2(d['f0'] / (440 * 2 ** ((k[1] - 69) / 12))), d['B'], d['rms']), ' '.join('%d:%.0f/%.1f/%.1f' % (p + 1, d['lv'][p] - d['lv'][:8].max(), d['early'][p], d['late'][p]) for p in i))
