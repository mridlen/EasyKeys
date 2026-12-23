"""Where in frequency modelled strings are louder or softer than recorded ones: tilt.py <recorded.pkl> <strength> <model.pkl>...
In dB for each octave band, averaged over the keys, each key first made equally loud."""
import sys, warnings, numpy as np
from strings import table
warnings.simplefilter('ignore')
edges = 440 * 2.0 ** np.arange(-3.5, 5)
def bands(d):
    p = 10 ** (np.nan_to_num(d['lv'], nan=-200) / 10); p = p / p.sum(); i = np.digitize(d['fs'], edges)
    return np.array([p[i == b + 1].sum() for b in range(len(edges) - 1)])
rec = {k[1]: d for k, d in table(sys.argv[1]).items() if k[0] == sys.argv[2]}
print('Hz    ', ' '.join('%6.0f' % (e * 2 ** .5) for e in edges[:-1]))
for path in sys.argv[3:]:
    a = []
    for (s, key), m in table(path).items():
        r = rec[min(rec, key=lambda k: abs(k - key))]; x, y = bands(m), bands(r)
        a.append(np.where((x > 0) & (y > 0), 10 * np.log10((x + 1e-9) / (y + 1e-9)), np.nan))
    print('model ', ' '.join('%6.1f' % v for v in np.nanmean(a, 0))); print('spread', ' '.join('%6.1f' % v for v in np.nanstd(a, 0)))
