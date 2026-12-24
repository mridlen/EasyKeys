"""Measures the air in held wind notes: how loud it is in each octave against the whole tone, how it gathers around the partials
(the tube rings with it too), how it pulses with the reed or jet, and how strong the first puff is.

breath.py <folder of recordings named by note> [<folder> ...]     Needs numpy and ffmpeg."""
import os, sys
import numpy as np
from multiprocessing import Pool
from measure import load, note, pitch, SR
OCT = 250 * 2. ** np.arange(7)
AT = (.12, .2, .3, .5)          # how far from a partial, in parts of the fundamental
db = lambda x: 10 * np.log10(np.maximum(x, 1e-16))

def job(a):
    p, key = a; x = load(p)[:SR * 6]
    if len(x) < SR: return None
    e = np.sqrt(np.convolve(x ** 2, np.ones(480) / 480, 'same'))[::480]; top = np.percentile(e, 90); on = int(np.argmax(e > top * .03)); end = len(e) - int(np.argmax(e[::-1] > top * .3))
    b0, b1 = (on + 35) * 480, min((end - 8) * 480, (on + 350) * 480)
    if b1 - b0 < SR // 2: return None
    mid = x[b0:b1]; f0 = pitch(mid, 440 * 2 ** ((key - 69) / 12)); total = np.mean(mid ** 2)
    # Thirty-two turns in a window that hides what is far off well enough to see 80 dB down; it follows the pitch between windows
    L = min(int(32 * SR / f0), len(mid)); w = np.blackman(L); norm = np.sum(w ** 2) * SR / 2; F = 1 << int(np.ceil(np.log2(L)) + 1); df = SR / F; out = {a: [] for a in AT}; hz = []; tone = []; wide = SR * np.sum(w ** 2) / np.sum(w) ** 2
    for s in range(0, len(mid) - L + 1, L // 2):
        P = np.abs(np.fft.rfft(mid[s:s + L] * w, F)) ** 2 / norm; best = []
        for n in range(1, 5):
            i0, i1 = int(n * f0 * .975 / df), int(n * f0 * 1.025 / df) + 2; i = i0 + int(np.argmax(P[i0:i1])); best.append((P[i], i * df / n))
        f = sorted(best)[-1][1]; n = np.arange(1, int(17000 / f)); hz.append(f)
        # What is truly a tone: the peak at a partial, without the air that is there too
        peak = np.array([P[int(m * f / df) - 3:int(m * f / df) + 5].max() for m in n]); by = np.array([P[int((m + .3) * f / df)] / 2 + P[int((m - .3) * f / df)] / 2 for m in n])
        tone.append([np.sum(np.maximum(0, peak - 6 * by)[(n * f > q / 2 ** .5) & (n * f <= q * 2 ** .5)]) * wide for q in OCT])
        for a in AT: out[a].append([np.mean([P[int((m * f + d * a * f) / df)] for m in n if q / 2 ** .5 < m * f <= q * 2 ** .5 for d in (-1, 1)] or [np.nan]) for q in OCT])
    air = np.array([np.nanmean(np.array(out[a]), 0) for a in AT]) / total  # per hertz
    air = np.vstack([air, np.mean(tone, 0) / total])
    # What pulses: the envelope of the top of the noise, turn by turn
    X = np.fft.rfft(mid); fr = np.fft.rfftfreq(len(mid), 1 / SR); X[(fr < 6000) | (fr > 14000)] = 0; h = np.fft.irfft(X, len(mid)) ** 2; E = np.abs(np.fft.rfft(h * np.hanning(len(h)))); k = np.median(hz) / (SR / len(mid)); pulse = E[int(k) - 4:int(k) + 6].max() / E[0]
    slow = np.sqrt(np.convolve(h, np.ones(2400) / 2400, 'valid')[::1200]); sway = np.std(20 * np.log10(slow + 1e-9))
    first = x[on * 480:on * 480 + 2880]; B = np.fft.rfft(first * np.hanning(len(first))); q = np.fft.rfftfreq(len(first), 1 / SR); M = np.fft.rfft(mid[:2880] * np.hanning(2880)); hi = q > 5000
    return os.path.basename(os.path.dirname(p)), key, air, pulse, sway, float(db(np.sum(np.abs(B[hi]) ** 2)) - db(np.sum(np.abs(M[hi]) ** 2)))

if __name__ == '__main__':
    jobs = [(f'{d}/{f}', note(f)) for d in sys.argv[1:] for f in sorted(os.listdir(d)) if f.lower().endswith(('.wav', '.flac')) and note(f) is not None]
    with Pool(3) as p: out = [r for r in p.imap_unordered(job, jobs, 4) if r]
    print('%-14s dB per hertz against the tone, octaves %s' % ('', ' '.join('%5d' % o for o in OCT)))
    for d in sorted({r[0] for r in out}):
        mine = [r for r in out if r[0] == d]; A = db(np.nanmedian([r[2] for r in mine], 0)); print('%-14s pure tone in all       %s' % (d, ' '.join('%5.0f' % v for v in A[-1])))
        for i, a in enumerate(AT): print('%-14s %.2f from a partial   %s' % (d if i == 0 else '', a, ' '.join('%5.0f' % v for v in A[i])), '| %d notes, pulses %.2f, sways %.1f dB, first puff %+.0f dB' % (len(mine), *np.median([r[3:] for r in mine], 0)) if i == 0 else '')
