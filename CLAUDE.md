# Building and testing EasyKeys

These limits are for the 14 GB, 8-thread laptop that EasyKeys is made on.

- Build with 6 jobs, and always say so: `cmake --build <folder> -j6`. Ninja's own choice is more, and has run the laptop out of memory before.
  Use 4 when little memory is free (see `free -h`).
- One build at a time.
- Run the tests three sections at a time: `easykeys_tests --jobs=3`. Some measure how much processor time an instrument takes, and fail when
  it is crowded: run such a section again alone, with `--only=<name>`, before taking it for a fault.
