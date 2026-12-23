#!/usr/bin/env python3
"""Puts what `easykeys_tests --levels` printed into src/library/Levels.cpp, in place of what was there for the same sounds.
Usage: levels.py <printed> [<target it was printed for> <target wanted>]"""
import re, sys
from pathlib import Path
path = Path(__file__).resolve().parent.parent / "src/library/Levels.cpp"
line = re.compile(r'\{ "([^"]*)", "([^"]*)", (-?[\d.]+)f \}')
text = path.read_text()
before, rest = text.split("        // levels begin\n"); old, after = rest.split("        // levels end\n")
levels = {(a, b): float(c) for a, b, c in line.findall(old) if a}
for a, b, c in line.findall(Path(sys.argv[1]).read_text()): levels[a, b] = float(c)
rows = "".join(f'        {{ "{a}", "{b}", {c:.1f}f }},\n' for (a, b), c in sorted(levels.items()) if abs(c) >= 0.05)
path.write_text(before + "        // levels begin\n" + rows + "        // levels end\n" + after)
print(len(levels), "levels")
