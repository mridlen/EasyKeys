# Measuring held notes

How `src/instruments/HeldTable.h`, which the Modelled Brass, Woodwinds and Strings play from, was made. It holds numbers
only; the recordings are in `CREDITS.md`, and stay outside the repository.

1. Put recordings of single held notes in a folder for each instrument, named by note (`..._C4_...`). The folder's name
   is the instrument's in `table.py` (`FROM`): `trumpet`, `trumpet-vib`, `horn-mute`, `saxello` and so on.
2. `measure.py w-brass.pkl <folder> [<folder> ...]` finds the partials, the noise between them, and how each note starts,
   trembles and stops. A family can be measured in several files, side by side.
3. `table.py <folder with the w-*.pkl> ../../src/instruments/HeldTable.h` splits that into what the lips, reed, jet or bow
   gives and what the bell or body does, writes the table, and says how far it is from the recordings, in dB.
4. `life.py life.pkl <folder> [<folder> ...]` measures what changes while a note is held: when each partial comes in, how far
   it overshoots and how it trembles by itself. `life.py --table life.pkl ../../src/instruments/HeldLife.h` writes that down.
5. `breath.py <folder> [<folder> ...]` measures the air in woodwinds: how loud, how it gathers around the partials, how much it
   moves. Run it on notes from `easykeys_tests --notes` too, to compare. The numbers in `HeldModule.cpp` (`breaths`) are a little
   more than that by choice.

Needs Python with numpy, and ffmpeg. To compare, `easykeys_tests --notes=<folder> --instrument=brass --keys=48,60,72 --held=3`
writes notes that `measure.py` can read.
