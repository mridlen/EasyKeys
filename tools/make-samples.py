#!/usr/bin/env python3
"""Builds EasyKeys' sample packs from their original, freely licensed recordings.

    tools/make-samples.py <output folder> [piano] [epiano]

Only needed to change the packs. Downloads are pinned to a commit and kept in
~/.cache/easykeys/samples, so running it again is quick. Needs ffmpeg.
"""
import concurrent.futures, os, pathlib, re, subprocess, sys, urllib.parse, urllib.request
from xml.sax.saxutils import quoteattr

CACHE = pathlib.Path.home() / ".cache/easykeys/samples"
RAW = "https://raw.githubusercontent.com/sfzinstruments"
PIANO = "SalamanderGrandPiano/3382bf9496bba2486f5ab0de55a264d1dfc38404"
RHODES = "jlearman.jRhodes3d/4508215a0ec6613a2af19d6f4dc7b329e0e7bba0"


def fetch(source, path):
    target = CACHE / source / path
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        part = target.with_name(target.name + ".part")
        with urllib.request.urlopen(f"{RAW}/{source}/{urllib.parse.quote(path)}", timeout=120) as r:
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


if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    wanted = sys.argv[2:] or ["piano", "epiano"]
    for w in wanted: {"piano": piano, "epiano": epiano}[w](pathlib.Path(sys.argv[1]))
