"""Measures held notes (winds, brass, bowed strings): how loud each partial is, how much noise there is between them, and
how a note starts, trembles and stops.

measure.py <out.pkl> <folder of recordings named by note> [<folder> ...]
Prints a line for every recording. Needs numpy and ffmpeg."""
import sys, os, re, subprocess, pickle, warnings
import numpy as np
from multiprocessing import Pool
SR = 48000
PC = dict(c=0, d=2, e=4, f=5, g=7, a=9, b=11)
BANDS = 125 * 2 ** (np.arange(0, 15) / 2)  # noise is measured in half octaves from here
np.seterr(all="ignore"); warnings.simplefilter("ignore")
db = lambda x: 20 * np.log10(np.maximum(x, 1e-9))

def load(p):
    r = subprocess.run(['ffmpeg', '-v', 'error', '-i', p, '-f', 'f32le', '-ac', '1', '-ar', str(SR), '-'], capture_output=True).stdout
    return np.frombuffer(r, '<f4').astype(float)

def note(n):
    m = re.search(r'(?:^|[_ .-])([A-Ga-g])([#sb]?)(-?\d)(?=[_ .-]|$)', os.path.splitext(n)[0])
    return PC[m[1].lower()] + {'': 0, '#': 1, 's': 1, 'b': -1}[m[2]] + 12 * int(m[3]) + 12 if m else None

def pitch(x, near):
    """The fundamental, within a semitone and a half of the name in whichever octave fits best."""
    N = 1 << 15; seg = x[:N] if len(x) >= N else np.pad(x, (0, N - len(x))); S = np.abs(np.fft.rfft(seg * np.hanning(N), 4 * N)); hz = SR / (4 * N)
    best = None
    for o in (-1, 0, 1, 2):
        for c in np.arange(-150, 151, 5):
            f = near * 2 ** (o + c / 1200); n = np.arange(1, 13); k = n * f / hz; k = k[k < len(S) - 9]
            at = lambda q: np.array([S[int(i) - 4:int(i) + 6].max() for i in q])
            on, off = at(k), at(k[:-1] + f / hz / 2)
            s = np.sum(np.sqrt(on)) - 1.3 * np.sum(np.sqrt(off))
            # an octave too low has empty odd partials
            if o <= 1 and np.sum(on[0::2] ** 2) < 1e-3 * np.sum(on[1::2] ** 2): continue
            if best is None or s > best[0]: best = (s, f)
    return best[1] if best else near

def job(a):
    p, key = a; x = load(p)
    if len(x) < SR // 3: return None
    e = np.sqrt(np.convolve(x ** 2, np.ones(480) / 480, 'same'))[::480]; top = np.percentile(e, 95)
    on = int(np.argmax(e > top * .05)); end = len(e) - int(np.argmax(e[::-1] > top * .1)); a0, a1 = on + (end - on) // 4, on + (end - on) * 3 // 4
    mid = x[a0 * 480:a1 * 480]
    if len(mid) < SR // 8: return None
    # five seconds say it all
    if a1 - a0 > 400: a1 = a0 + 400; mid = x[a0 * 480:a1 * 480]
    if a0 - on > 100: a0 = on + 100; a1 = min(a1, a0 + 400)
    stop = min(len(x), end * 480, a1 * 480 + 4800)
    f0 = pitch(mid, 440 * 2 ** ((key - 69) / 12)); key = int(round(69 + 12 * np.log2(f0 / 440)))
    L = int(min(max(SR * 8 / f0, 2048), 16384)); w = np.hanning(L); w /= w.sum() / 2; F = 1 << int(np.ceil(np.log2(L)) + 1); df = SR / F
    count = int(min(80, 18000 / f0)); H, C, Z, T = [], [], [], []; f = f0
    for s in range(max(0, on * 480 - L // 2), stop - L, max(480, L // 4)):
        S = np.abs(np.fft.rfft(x[s:s + L] * w, F)); lv = np.zeros(count)
        # follow the pitch by its strongest low partials
        best = [];
        for n in range(1, min(6, count) + 1):
            i0, i1 = int(n * f0 * .965 / df), int(n * f0 * 1.036 / df) + 2; i = i0 + int(np.argmax(S[i0:i1])); best.append((S[i], i * df / n))
        best.sort(reverse=True); f = np.average([b[1] for b in best[:3]], weights=[b[0] + 1e-12 for b in best[:3]])
        for n in range(1, count + 1):
            r = max(2 / L * SR, n * f * .006); i0, i1 = int((n * f - r) / df), int((n * f + r) / df) + 2; lv[n - 1] = S[i0:i1].max() if i1 < len(S) else 0
        # between the partials, now and then
        z = np.full(len(BANDS), np.nan)
        if len(H) % 4: H.append(lv); C.append(1200 * np.log2(f / f0)); Z.append(z); T.append((s + L / 2) / SR - on * .01); continue
        q = np.arange(1, count) * f + f / 2; q = q[q < SR / 2 - 100]; g = np.array([np.mean(S[int((c - f * .12) / df):int((c + f * .12) / df) + 1] ** 2) for c in q])
        for b, c in enumerate(BANDS):
            u = (q > c / 2 ** .25) & (q <= c * 2 ** .25)
            if u.any(): z[b] = np.mean(g[u])
        H.append(lv); C.append(1200 * np.log2(f / f0)); Z.append(z); T.append((s + L / 2) / SR - on * .01)
    H, C, Z, T = map(np.array, (H, C, Z, T)); u = (T > (a0 - on) * .01) & (T < (a1 - on) * .01)
    if u.sum() < 3: u = T > T.max() / 3
    level = np.sqrt(np.median(H[u] ** 2, 0) + 1e-20); loud = np.sqrt(np.sum(H ** 2, 1) + 1e-20); steady = np.median(loud[u])
    # Hann noise bandwidth: mean square per hertz of a sine-normalised spectrum
    hertz = SR * np.sum(np.hanning(L) ** 2) / np.sum(np.hanning(L)) ** 2
    noise = np.sqrt(np.nanmedian(Z[u], 0) / hertz)  # per root hertz, against partials as peak amplitudes
    def rises(sel):
        v = np.sqrt(np.sum(H[:, sel] ** 2, 1)); m = np.median(v[u]); return float(T[np.argmax(v > .5 * m)])
    n = np.arange(1, count + 1); rise = [rises(s) if s.any() else np.nan for s in (n <= 2, (n > 2) & (n <= 6), n > 6)]
    tone = C[u] - np.convolve(C[u], np.ones(9) / 9, 'same') if u.sum() > 18 else C[u] * 0
    step = max(480, L // 4) / SR; sp = np.abs(np.fft.rfft((C[u] - C[u].mean()) * np.hanning(u.sum()), 4096)); fr = np.fft.rfftfreq(4096, step); v = (fr > 3) & (fr < 9); vib = float(fr[v][np.argmax(sp[v])]) if v.any() else 0
    scoop = float(np.median(C[(T > 0) & (T < .12)]) - np.median(C[u])) if ((T > 0) & (T < .12)).any() else 0
    return dict(file=os.path.relpath(p), folder=os.path.basename(os.path.dirname(p)), key=key, f0=f0, strength=(re.search(r'[_](v\d|ppp|pp|p|mp|mf|ff|fff|f)(?=[_.])', os.path.basename(p)) or [0, ''])[1],
                level=level, loud=float(steady), noise=noise, rise=rise, scoop=scoop, shake=float(np.std(C[u])), rate=vib, seconds=(end - on) * .01, tremor=float(np.std(db(loud[u]))))

if __name__ == '__main__':
    jobs = [(f'{d}/{f}', note(f)) for d in sys.argv[2:] for f in sorted(os.listdir(d)) if f.lower().endswith(('.wav', '.flac')) and note(f) is not None]
    with Pool(2) as p: out = [r for r in p.imap(job, jobs, 4) if r]
    pickle.dump(out, open(sys.argv[1], 'wb'))
    for r in sorted(out, key=lambda r: (r['folder'], r['key'], r['strength'])):
        print('%-16s %3d %6.1f %-3s %5.1f dB rise %s scoop %+4.0f shake %3.0f ct %.1f Hz | %s | %s' % (r['folder'], r['key'], r['f0'], r['strength'], db(r['loud']), ' '.join('%.2f' % v for v in r['rise']), r['scoop'], r['shake'], r['rate'],
              ' '.join('%.0f' % v for v in db(r['level'][:14] / r['loud'])), ' '.join('%.0f' % v for v in db(r['noise'] / r['loud'])[::2])))
