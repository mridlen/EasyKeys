#!/usr/bin/env python3
"""Builds EasyKeys' sample packs from their original, freely licensed recordings.

    tools/make-samples.py <output folder> [piano] [epiano] [bells] [strings]

Only needed to change the packs. Downloads are pinned to a commit and kept in
~/.cache/easykeys/samples, so running it again is quick. Needs ffmpeg, and numpy for bells and strings.
"""
import concurrent.futures, json, os, pathlib, re, subprocess, sys, urllib.parse, urllib.request
from xml.sax.saxutils import quoteattr

CACHE = pathlib.Path.home() / ".cache/easykeys/samples"
PIANO = "SalamanderGrandPiano/3382bf9496bba2486f5ab0de55a264d1dfc38404"
VCSL = "VCSL/c1ea7bcc3c7309650ab0da9d15c9cd1fbc4a4c7e"
VSCO = "VSCO-2-CE/440300901dfe9275fd84e0b7763af1f8443ae62e"
RHODES = "jlearman.jRhodes3d/4508215a0ec6613a2af19d6f4dc7b329e0e7bba0"


def owner(source):
    return "sgossner" if source in (VCSL, VSCO) else "sfzinstruments"


def fetch(source, path):
    target = CACHE / source / path
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        part = target.with_name(target.name + ".part")
        with urllib.request.urlopen(f"https://raw.githubusercontent.com/{owner(source)}/{source}/{urllib.parse.quote(path)}", timeout=120) as r:
            part.write_bytes(r.read())
        part.rename(target)
    return target


def convert(source, path, out, skip=0):
    """16-bit FLAC, starting `skip` samples in, with the first 2 ms faded in."""
    if not out.exists():
        part = out.with_name("part-" + out.name)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", fetch(source, path), "-map_metadata", "-1", "-af",
                        f"atrim=start_sample={skip},asetpts=N/SR/TB,afade=t=in:d=0.002,"
                        "aresample=osf=s16:dither_method=triangular", "-compression_level", "8", part], check=True)
        part.rename(out)


def build(folder, name, by, credit, gain, touch, jobs, zones):
    """touch: whether the recordings are all equally loud, so that velocity has to set their level."""
    folder.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(2) as pool:  # gentle on small machines
        for i, _ in enumerate(pool.map(lambda j: convert(j[0], j[1], folder / j[2], j[3]), jobs)):
            if i % 20 == 19 or i + 1 == len(jobs): print(f"{name}: {i + 1}/{len(jobs)}", flush=True)
    lines = [f"<Bank name={quoteattr(name)} by={quoteattr(by)} credit={quoteattr(credit)} gain=\"{gain}\" touch=\"{int(touch)}\">"]
    for z in zones:
        lines.append("  <Zone " + " ".join(f"{k}={quoteattr(str(v))}" for k, v in z.items()) + "/>")
    (folder / "CREDITS.txt").write_text(credit + "\n")  # goes wherever the recordings go
    (folder / "bank.xml").write_text("\n".join(lines + ["</Bank>", ""]))


def piano(out):
    defines = lambda path: {k: int(v) for k, v in re.findall(r"#define \$(\w+) (-?\d+)", fetch(PIANO, path).read_text())}
    tune = defines("Data/tune_ret.txt")
    regions = re.findall(r"lokey=(\d+) hikey=(\d+) pitch_keycenter=(\d+) sample=(\S+?)\$VEL", fetch(PIANO, "Data/region.txt").read_text())
    # Half of the sixteen layers, each covering its neighbour's velocities too
    layers = [(2, 1, 34), (4, 35, 43), (6, 44, 50), (8, 51, 64), (10, 65, 80), (12, 81, 96), (14, 97, 112), (16, 113, 127)]
    jobs, zones = [], []
    for layer, soft, hard in layers:
        offsets = defines(f"Data/vel_{layer:02}.txt")
        for i, (low, high, root, note) in enumerate(regions, 1):
            file = f"{note}v{layer}.flac".replace("#", "s")
            jobs.append((PIANO, f"Samples/{note}v{layer}.flac", file, max(0, offsets[f"OFF{i:02}"] - 96)))
            z = dict(file=file, root=root, low=low, high=high, soft=soft, hard=hard, tune=tune[f"TUNE{i:02}"])
            if int(low) >= 89: z["undamped"] = 1  # the top strings have no dampers
            zones.append(z)
    for i in range(1, 89):
        jobs.append((PIANO, f"Samples/rel{i}.flac", f"rel{i}.flac", 0))
        zones.append(dict(file=f"rel{i}.flac", root=20 + i, low=20 + i, high=20 + i, soft=1, hard=127, gain=-37, on="release"))
    build(out / "piano", "Grand Piano", "Salamander Grand Piano by Alexander Holm",
          "Salamander Grand Piano by Alexander Holm, with tuning by Markus Fiedler and key mapping by kinwie. "
          "https://github.com/sfzinstruments/SalamanderGrandPiano "
          "Licence: CC BY 3.0, https://creativecommons.org/licenses/by/3.0/ "
          "Changed for EasyKeys: eight of sixteen velocity layers, 16 bits, silence before each note removed.",
          -9, False, jobs, zones)


def key(name):
    """Middle C is C4 is 60."""
    if re.fullmatch(r"\d+", name): return int(name)
    letter, accidental, octave = re.fullmatch(r"([A-G])([b#]?)(-?\d+)", name.strip()).groups()
    return {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}[letter] + {"": 0, "b": -1, "#": 1}[accidental] + 12 * (int(octave) + 1)


def epiano(out):
    sfz = re.sub(r"//.*", "", fetch(RHODES, "jRhodes3d-mono-no-xfade.sfz").read_text())
    jobs, zones, inherited = [], [], {}
    for tag, body in re.findall(r"<(\w+)>([^<]*)", sfz):
        values = dict(re.findall(r"(\w+)=(.*?)(?=\s+\w+=|\s*$)", body, re.S))
        if tag != "region":
            inherited = values if tag == "group" else inherited
            continue
        v = {**inherited, **values}
        path = v["sample"].strip().replace("\\", "/")
        if not path.startswith("jRhodes3d-mono/"): path = "jRhodes3d-mono/" + path
        file = path.split("/")[-1]
        jobs.append((RHODES, path, file, int(v.get("offset", 0))))
        zones.append(dict(file=file, root=key(v.get("pitch_keycenter") or v["key"]), low=key(v.get("lokey") or v["key"]),
                          high=key(v.get("hikey") or v["key"]), soft=v.get("lovel", 1), hard=v.get("hivel", 127),
                          tune=v.get("tune", 0), gain=v.get("volume", 0)))
    build(out / "epiano", "Electric Piano", "jRhodes3d by Jeff Learman",
          "jRhodes3d by Jeff Learman. https://github.com/sfzinstruments/jlearman.jRhodes3d "
          "Licence: CC BY 4.0, https://creativecommons.org/licenses/by/4.0/ "
          "Changed for EasyKeys: key and velocity levels adapted.",
          -9, True, jobs, zones)


def listing(source):
    """Every file in a repository."""
    target = CACHE / source / "files.json"
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        name, commit = source.split("/")
        with urllib.request.urlopen(f"https://api.github.com/repos/{owner(source)}/{name}/git/trees/{commit}?recursive=1", timeout=60) as r:
            target.write_bytes(r.read())
    return [f["path"] for f in json.loads(target.read_text())["tree"]]


def read(source, path):
    """Stereo samples, all at 44.1 kHz."""
    import numpy as np
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", fetch(source, path), "-f", "f32le", "-ac", "2", "-ar", str(RATE), "-"],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, np.float32).reshape(-1, 2).astype(np.float64)


RATE = 44100


def loudness(x, seconds=0.05):
    """Level of each moment, smoothed over this long."""
    import numpy as np
    n = max(1, int(seconds * RATE))
    total = np.concatenate([np.zeros(n), np.cumsum((x ** 2).mean(1))])
    return np.sqrt(np.maximum(0, total[n:] - total[:-n]) / n)


def trimmed(x, part, before):
    """From just before it first reaches this part of its full level."""
    import numpy as np
    level = loudness(x, 0.01)
    start = max(0, int(np.argmax(level > level.max() * part)) - int(before * RATE))
    return x[start:].copy()


def cents_off(x, hz):
    """How sharp the strongest frequency near this one is."""
    import numpy as np
    m = x.mean(1)[int(0.1 * RATE):int(1.6 * RATE)]
    size = 1 << 19
    s = np.abs(np.fft.rfft(m * np.hanning(len(m)), size))
    a, b = int(hz * 0.975 * size / RATE), int(hz * 1.025 * size / RATE) + 2
    return 1200 * np.log2((a + np.argmax(s[a:b])) * RATE / size / hz)


def looped(x):
    """A steady stretch that goes round without being noticed: evens out its level, finds two
    places that are alike, and blends the approach to one into the approach to the other.
    Returns the samples and where the loop starts and ends."""
    import numpy as np
    settle, blend = int(0.8 * RATE), int(0.35 * RATE)
    last = min(len(x) - int(0.7 * RATE), int(6.0 * RATE))
    level = loudness(x, 0.5)
    level = np.concatenate([level[len(level) - len(x):][int(0.25 * RATE):], np.full(int(0.25 * RATE), level[-1])])[:len(x)]
    usual = np.median(level[settle:last])
    gain = np.clip(usual / np.maximum(level, 1e-9), 0.5, 2.0)
    arrive = np.clip((np.arange(len(x)) - 0.4 * RATE) / (0.6 * RATE), 0, 1)
    x = x * (1 + (gain - 1) * arrive)[:, None]

    m = x.mean(1)
    best = (-2.0, 0, 0)
    for start in range(settle + blend, last - int(2.2 * RATE), int(0.05 * RATE)):
        a = m[start - blend:start]
        rest = m[start - blend + int(2.0 * RATE):last]
        if len(rest) <= blend: break
        size = 1 << int(np.ceil(np.log2(len(rest) + blend)))
        match = np.fft.irfft(np.fft.rfft(rest, size) * np.conj(np.fft.rfft(a, size)), size)[:len(rest) - blend]
        total = np.concatenate([[0], np.cumsum(rest ** 2)])
        match = match / np.sqrt((total[blend:blend + len(match)] - total[:len(match)]) * (a ** 2).sum() + 1e-20)
        i = int(np.argmax(match))
        if match[i] > best[0]: best = (float(match[i]), start, start + int(2.0 * RATE) + i)
    alike, start, end = best
    t = np.linspace(0, 1, blend, endpoint=False)[:, None]
    out, into = np.cos(t * np.pi / 2), np.sin(t * np.pi / 2)
    even = 1 / np.sqrt(1 + 2 * out * into * max(0.0, alike))  # what is alike adds up to more
    x[end - blend:end] = (x[end - blend:end] * out + x[start - blend:start] * into) * even
    return x[:end + 8], start, end, alike


def store(x, out, fade):
    import numpy as np
    x = x.copy()
    n = int(0.002 * RATE)
    x[:n] *= np.linspace(0, 1, n)[:, None]
    if fade > 0:
        n = min(len(x), int(fade * RATE))
        x[-n:] *= (np.cos(np.linspace(0, np.pi, n))[:, None] + 1) / 2
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "f32le", "-ac", "2", "-ar", str(RATE), "-i", "-", "-map_metadata", "-1",
                    "-af", "aresample=osf=s16:dither_method=triangular", "-compression_level", "8", out],
                   input=x.astype(np.float32).tobytes(), check=True)


def prepare(job):
    """One recording, brought to the same level as all others."""
    import numpy as np
    source, path, out, kind, longest, hz = job
    x = read(source, path)
    x -= x.mean(0)
    note = {}
    if kind == "loop":
        x = trimmed(x, 0.2, 0.03)
        x, start, end, alike = looped(x)
        note = dict(loopStart=start, loopEnd=end)
        level, fade = np.sqrt((x[start:end] ** 2).mean()), 0
        # Some begin with an accent that would stick out of every chord
        n = int(0.04 * RATE)
        now = np.convolve(loudness(np.pad(x, ((n // 2, n - n // 2 - 1), (0, 0))), 0.04), np.ones(n) / n, "same")[:len(x)]
        calm = np.minimum(1, 1.5 * level / np.maximum(now, 1e-9))
        calm[start:] = 1
        x *= calm[:, None]
        note["alike"] = alike
    else:
        x = trimmed(x, 0.1, 0.004 if kind == "struck" else 0.012)[:int(longest * RATE)]
        level, fade = loudness(x, 0.25 if kind == "struck" else 0.12).max(), min(longest * 0.3, len(x) / RATE * 0.3)
        if hz: note["tune"] = round(-cents_off(x, hz), 1)
    wanted, possible = 0.1 / level, 0.95 / np.abs(x).max()
    x *= min(wanted, possible)
    if possible < wanted: note["gain"] = round(20 * np.log10(wanted / possible), 1)
    store(x, out, fade)
    return note


def spread(recordings, low=0, high=127):
    """Gives every recorded key the keys around it. recordings: {key: anything}."""
    keys = sorted(recordings)
    for i, k in enumerate(keys):
        yield k, low if i == 0 else (keys[i - 1] + k) // 2 + 1, high if i == len(keys) - 1 else (k + keys[i + 1]) // 2


def family(out, pack, name, by, credit, banks):
    """A folder with several banks in it. banks: {folder: (gain, kind, longest, undamped, tuned, layers, [(source, path, key, layer, turn)])}."""
    (out / pack).mkdir(parents=True, exist_ok=True)
    for bank, (gain, kind, longest, undamped, tuned, layers, files) in banks.items():
        folder = out / pack / bank
        folder.mkdir(parents=True, exist_ok=True)
        jobs, zones = [], []
        for layer, (soft, hard) in enumerate(layers):
            mine = {}
            for source, path, k, l, turn in files:
                if l == layer: mine.setdefault(k, []).append((source, path, turn))
            for k, low, high in spread(mine):
                for source, path, turn in sorted(mine[k], key=lambda m: m[2]):
                    file = f"{k}-{layer + 1}{'ab'[turn]}.flac"
                    jobs.append((source, path, folder / file, kind, longest, 440 * 2 ** ((k - 69 + tuned) / 12) if tuned is not None else 0))
                    z = dict(file=file, root=k, low=low, high=high, soft=soft, hard=hard)
                    if len(mine[k]) > 1: z.update(turn=turn, turns=len(mine[k]))
                    if undamped: z["undamped"] = 1
                    zones.append(z)
        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            notes = list(pool.map(prepare, jobs))
        for z, n in zip(zones, notes):
            alike = n.pop("alike", None)
            if alike is not None and alike < 0.5: print(f"{bank} {z['file']}: the two ends of the loop are only {alike:.2f} alike")
            z.update({k: v for k, v in n.items() if v})
        lines = [f"<Bank name={quoteattr(name)} by={quoteattr(by)} credit={quoteattr(credit)} gain=\"{gain}\" touch=\"1\">"]
        lines += ["  <Zone " + " ".join(f"{k}={quoteattr(str(v))}" for k, v in z.items()) + "/>" for z in zones]
        (folder / "bank.xml").write_text("\n".join(lines + ["</Bank>", ""]))
        print(f"{pack}/{bank}: {len(zones)} recordings, {sum(f.stat().st_size for f in folder.glob('*.flac')) / 1e6:.1f} MB", flush=True)
    (out / pack / "CREDITS.txt").write_text(credit + "\n")


VERSILIAN = ("Licence: CC0 1.0, public domain, https://creativecommons.org/publicdomain/zero/1.0/ "
             "Changed for EasyKeys: a selection, trimmed, brought to the same level and to 16 bits")


def bells(out):
    folder = "Idiophones/Struck Idiophones/"
    files = [f for f in listing(VCSL) if f.startswith(folder) and f.endswith(".wav")]
    def pick(pattern, layers, up):
        found = []
        for f in files:
            m = re.fullmatch(pattern, f[len(folder):])
            if m: found.append((VCSL, f, key(m["key"]) + up, layers.index(m["layer"]) if layers else 0, 0))
        return found
    two, three = [(1, 75), (76, 127)], [(1, 50), (51, 95), (96, 127)]
    family(out, "bells", "Bells", "Versilian Community Sample Library",
           "Versilian Community Sample Library (VCSL) by Versilian Studios and contributors. https://github.com/sgossner/VCSL " + VERSILIAN + ".", {
        # Most are named an octave below where they sound. Tuned by their strongest partial, which
        # for tubular bells is an octave above the note that is heard.
        "glockenspiel": (-4, "struck", 7, True, 0, three, pick(r"Glockenspiel/glock_(?P<layer>[a-z]+)_(?P<key>[A-G]#?\d)_\d+\.wav", ["soft", "medium", "loud"], 12)),
        "chimes": (-2, "struck", 10, False, 0, [(1, 127)], pick(r"Hand Chimes/sus_(?P<key>[A-G]#?\d)_r01_main\.wav", None, 12)),
        "tubular": (0, "struck", 14, True, 12, two, pick(r"Tubular Bells 2/TB_hit_(?P<key>[A-G]#?\d)_(?P<layer>v\d)_\d\.wav", ["v2", "v4"], 0)),
        "vibes-soft": (0, "struck", 12, False, 0, two, pick(r"Vibraphone/Soft Mallets/Vibes_soft_(?P<key>[A-G]#?\d)_(?P<layer>v\d)_rr\d_Main\.wav", ["v1", "v2"], 12)),
        "vibes-hard": (0, "struck", 12, False, 0, two, pick(r"Vibraphone/Hard Mallets/Vibes_hard_(?P<key>[A-G]#?\d)_(?P<layer>v\d)_rr\d_Main\.wav", ["v2", "v3"], 12))})


def strings(out):
    # Which section plays which keys; its recordings just beyond them are used at the edges
    sections = {"Solo Contrabass": (28, 40), "Cello Section": (41, 54), "Viola Section": (55, 62), "Violin Section": (63, 127)}
    files = [f for f in listing(VSCO) if f.startswith("Strings/") and f.endswith(".wav")]
    def pick(styles):
        found = []
        for section, (low, high) in sections.items():
            mine = []
            for f in files:
                m = re.fullmatch(rf"Strings/{section}/(\w+)/\w+?_([A-G]#?\d)_v(\d)(?:_(?:rr|RR)?(\d))?\.wav", f)
                if m and m[1].lower() in styles: mine.append((f, key(m[2]) + 12, int(m[3]), int(m[4] or 1) - 1))
            hardest = max(v for _, _, v, _ in mine)
            for f, k, v, turn in mine:
                if low <= k <= high and turn < 2 and v in (1, hardest): found.append((VSCO, f, k, int(v == hardest), turn))
        return found
    two = [(1, 75), (76, 127)]
    family(out, "strings", "Strings", "VSCO 2 Community Edition",
           "VSCO 2 Community Edition by Versilian Studios: Sam Gossner, Simon Dalzell and contributors. https://github.com/sgossner/VSCO-2-CE " + VERSILIAN + ", long notes made to loop.", {
        "long": (0, "loop", 0, False, None, two, pick({"susvib"})),
        "tremolo": (0, "loop", 0, False, None, two, pick({"trem"})),
        "short": (0, "short", 1.5, False, None, two, pick({"spic"})),
        "plucked": (0, "struck", 2.5, False, None, two, pick({"pizz", "pizzt"}))})


if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    every = {"piano": piano, "epiano": epiano, "bells": bells, "strings": strings}
    for w in sys.argv[2:] or every: every[w](pathlib.Path(sys.argv[1]))
