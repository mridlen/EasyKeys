"""Measures what changes while a note is held, which is most of what tells an instrument from a synthesizer: when each partial
comes in and how far it overshoots, how each trembles by itself, and the narrow resonances of a body.

life.py <out.pkl> <folder of recordings named by note> [<folder> ...]     prints a summary for each folder
life.py --table <out.pkl> <HeldLife.h>                                   writes what the instruments use
Needs numpy and ffmpeg."""
import os, sys, pickle
import numpy as np
from multiprocessing import Pool
from measure import load, note, pitch, SR
NODES = np.array([1, 2, 3, 4, 6, 8, 12, 16, 24])
db = lambda x: 20 * np.log10(np.maximum(x, 1e-9))

def half(r):
    """How long, in steps, until a wavering is half forgotten."""
    r = r - r.mean(); v = np.mean(r * r)
    if v < 1e-9: return np.nan
    for k in range(1, len(r) // 3):
        if np.mean(r[k:] * r[:-k]) < .5 * v: return k
    return len(r) // 3

def job(a):
    p, key = a; x = load(p)[:SR * 7]
    if len(x) < SR // 2: return None
    e = np.sqrt(np.convolve(x ** 2, np.ones(480) / 480, 'same'))[::480]; top = np.percentile(e, 90); on = int(np.argmax(e > top * .03)); end = len(e) - int(np.argmax(e[::-1] > top * .25))
    if end - on < 70: return None
    b0, b1 = on + 45, min(end - 10, on + 400); mid = x[b0 * 480:b1 * 480]; f0 = pitch(mid, 440 * 2 ** ((key - 69) / 12)); key = int(round(69 + 12 * np.log2(f0 / 440)))
    # Four turns in a window: every partial falls on a bin of its own, and what is between two of them is noise
    L = int(round(4 * SR / f0)); hop = 192; w = np.hanning(L + 1)[:L]; w /= w.sum() / 2; N = int(min(24, 16000 / f0))
    s = np.arange(max(0, on * 480 - 4800 - L // 2), min(len(x) - L, b1 * 480), hop)
    if len(s) < 100: return None
    S = np.abs(np.fft.rfft(np.stack([x[i:i + L] * w for i in s]), axis=1)); A = S[:, 4 * np.arange(1, N + 1)]; Z = S[:, np.minimum(4 * np.arange(1, N + 1) + 2, S.shape[1] - 1)]
    t = (s + L / 2) / SR; held = (t > b0 * .01) & (t < b1 * .01)
    if held.sum() < 60: return None
    level = np.median(A[held], 0); hiss = np.sqrt(np.mean(Z[held] ** 2, 0)); total = np.sqrt(np.sum(A ** 2, 1)); steady = np.median(total[held])
    good = (level > 5 * hiss) & (db(level / steady) > -45)
    zero = t[np.argmax(total > .1 * steady)]
    late, slow, over = [np.full(N, np.nan) for _ in range(3)]
    for n in np.where(good)[0]:
        v = A[:, n] / level[n]; i5 = int(np.argmax(v > .5)); i1 = int(np.argmax(v > .12)); i9 = int(np.argmax(v > .85)); late[n] = t[i5] - zero; slow[n] = t[i9] - t[i1]; over[n] = db(v[(t > zero) & (t < zero + .25)].max())
    # Trembling: what they do together, and what each does by itself, without what hiss would add and without slow swells
    D = db(A[held]); k = int(.8 * SR / hop); box = np.ones(k | 1) / (k | 1)
    smooth = lambda v: np.convolve(np.pad(v, (k // 2, k // 2), 'reflect'), box, 'valid')[:len(v)] if len(v) > k else np.full(len(v), v.mean())
    D = np.stack([D[:, n] - smooth(D[:, n]) for n in range(N)], 1); W = level ** 2 * good; common = (D * W).sum(1) / max(W.sum(), 1e-20); own, time = np.full(N, np.nan), np.full(N, np.nan)
    for n in np.where(good)[0]:
        r = D[:, n] - common; own[n] = np.sqrt(max(0, np.var(r) - (6.14 * hiss[n] / level[n]) ** 2)); time[n] = half(r) * hop / SR
    # The noise at the start against the noise while it is held
    first = (t > zero - .02) & (t < zero + .08); burst = db(np.sqrt(np.mean(Z[first] ** 2, 0)) / np.maximum(hiss, 1e-9))
    return dict(file=p, folder=os.path.basename(os.path.dirname(p)), key=key, f0=f0, level=level / steady, good=good, late=late, slow=slow, over=over, own=own, time=time, common=float(np.std(common)), commontime=half(common) * hop / SR, burst=burst)

FROM = dict(trumpet=['trumpet'], horn=['horn'], trombone=['trombone'], tuba=['tuba'], flute=['flute'], recorder=['recorder-s', 'recorder-a'], clarinet=['clarinet'], oboe=['oboe'],
            bassoon=['bassoon'], soprano=['saxello'], tenor=['tenor'], violin=['violin'], viola=['violin', 'violas'], cello=['cellos'], bass=['bass'])

def table(source, to):
    rows = pickle.load(open(source, 'rb')); text = """#pragma once

// Made by tools/held/life.py from recordings (see CREDITS.md): numbers only, no sound. Not to be edited by hand.

namespace ek::held
{

inline constexpr int numLife = 9;
inline constexpr float lifeNodes[numLife] { %s }; // partials

/** How the partials of one instrument come and tremble. */
struct Life
{
    const char* name;
    float late[numLife], slow[numLife]; // ms: half there, after the first is heard; and how long it takes
    float over[numLife], own[numLife];  // dB: how far past its level at the start; how much it trembles by itself
};

inline constexpr Life lives[] {
""" % ', '.join('%.1ff' % n for n in NODES)
    def curve(folders, k, lo, hi):
        v = []
        for i, n in enumerate(NODES):
            a, b = (0 if i == 0 else (NODES[i - 1] + n) / 2), (n + .5 if i < 2 else 99 if i + 1 == len(NODES) else (NODES[i + 1] + n) / 2)
            q = [r[k][m - 1] for r in rows if r['folder'] in folders for m in range(1, len(r[k]) + 1) if a < m <= b and np.isfinite(r[k][m - 1]) and r['good'][m - 1]]
            v.append(np.clip(np.median(q), lo, hi) if len(q) > 4 else np.nan)
        v = np.array(v); v = np.interp(np.arange(len(v)), np.where(np.isfinite(v))[0], v[np.isfinite(v)]); p = np.pad(v, 1, 'edge')
        return (p[:-2] + 2 * p[1:-1] + p[2:]) / 4 # no more in it than the few notes say
    for name, folders in FROM.items():
        strings = name in ('violin', 'viola', 'cello')
        # All bowed recordings but the bass's are with vibrato, which the body turns into trembling: that is played, not measured here
        own = curve(['bass'] if strings else folders, 'own', 0, 4); over = np.clip(curve(folders, 'over', 0, 12) - 1.5 * own, 0, 6)
        text += '    { "%s",\n' % name + ',\n'.join('      { ' + ', '.join('%.1ff' % x for x in v) + ' }' for v in (curve(folders, 'late', 0, .12) * 1000, curve(folders, 'slow', .008, .2) * 1000, over, own)) + ' },\n'
    open(to, 'w').write(text + '};\n\n} // namespace ek::held\n')

if __name__ == '__main__':
    if sys.argv[1] == '--table': table(sys.argv[2], sys.argv[3]); sys.exit()
    jobs = [(f'{d}/{f}', note(f)) for d in sys.argv[2:] for f in sorted(os.listdir(d)) if f.lower().endswith(('.wav', '.flac')) and note(f) is not None]
    with Pool(3) as p: out = [r for r in p.imap_unordered(job, jobs, 4) if r]
    pickle.dump(out, open(sys.argv[1], 'wb'))
    for d in sorted({r['folder'] for r in out}):
        mine = [r for r in out if r['folder'] == d]
        def at(k, scale=1):
            v = []
            for i, n in enumerate(NODES):
                lo, hi = (n if i == 0 else (NODES[i - 1] + n) / 2), (n if i + 1 == len(NODES) else (NODES[i + 1] + n) / 2)
                q = [r[k][m - 1] for r in mine for m in range(1, len(r[k]) + 1) if (m == n or lo < m < hi) and np.isfinite(r[k][m - 1]) and r['good'][m - 1]]
                v.append('%5.1f' % (np.median(q) * scale) if len(q) > 2 else '    -')
            return ' '.join(v)
        print('%-16s %3d notes | common %.2f dB %.0f ms\n   late  %s\n   slow  %s\n   over  %s\n   own   %s\n   time  %s\n   burst %s' % (d, len(mine), np.median([r['common'] for r in mine]), 1000 * np.median([r['commontime'] for r in mine]), at('late', 1000), at('slow', 1000), at('over'), at('own'), at('time', 1000), at('burst')))
