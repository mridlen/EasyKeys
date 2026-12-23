"""How far the modelled strings are from recordings: compare.py <recorded.pkl> <strength> <model.pkl> [<older model.pkl>]
For each key of the model, the nearest recorded key: partials' levels, and their decay early (0.04-0.5 s) and late, in
words of the ratio model / recording. Lowest first."""
import sys, numpy as np
from strings import table
rec = {k[1]: d for k, d in table(sys.argv[1]).items() if k[0] == sys.argv[2]}
bands = [(0, 1), (1, 3), (3, 6), (6, 11), (11, 20)]
for path in sys.argv[3:]:
    print(path.split('/')[-1]); off = []
    for (s, key), m in sorted(table(path).items(), key=lambda a: a[0][1]):
        near = min(rec, key=lambda k: abs(k - key)); r = rec[near]; n = min(len(m['fs']), len(r['fs'])); line = []
        lm, lr = m['lv'][:n] - 10 * np.log10(np.nansum(10 ** (m['lv'][:n] / 10))), r['lv'][:n] - 10 * np.log10(np.nansum(10 ** (r['lv'][:n] / 10)))
        with np.errstate(all='ignore'):
            for a, b in bands:
                if a >= n: break
                q = slice(a, min(b, n)); g = lambda x: np.nanmedian(np.log2(np.clip(x[q], .02, 40)))
                line.append('%+4.0f %4.2f %4.2f' % (np.nanmedian(lm[q]) - np.nanmedian(lr[q]), 2 ** (g(m['early']) - g(r['early'])), 2 ** (g(m['late']) - g(r['late']))))
                off.append([abs(np.nanmedian(lm[q]) - np.nanmedian(lr[q])), abs(g(m['early']) - g(r['early'])), abs(g(m['late']) - g(r['late']))])
        print('%3d~%3d c%+3.0f B%.0e/%.0e' % (key, near, 1200 * np.log2(m['f0'] / (440 * 2 ** ((key - 69) / 12))), m['B'], r['B']), ' | '.join(line))
    print('typically off by %.1f dB, x%.2f early, x%.2f late' % (np.nanmedian([o[0] for o in off]), 2 ** np.nanmedian([o[1] for o in off]), 2 ** np.nanmedian([o[2] for o in off])))
