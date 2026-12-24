#include "Sequencer.h"

namespace ek
{

// Common ways of keeping time, written out for EasyKeys. Drums by the numbers of General MIDI: 36 bass drum, 37 rim, 38 snare,
// 39 clap, 42 and 46 closed and open hat, 41 45 48 toms, 49 crash, 51 ride, 56 cowbell, 62 to 64 congas, 70 maracas, 75 claves.

const char* const* Sequencer::partNames()
{
    static const char* const names[numPatterns] { "Beat", "Another", "With less", "Fill" };
    return names;
}

const std::vector<Sequencer::ReadyMade>& Sequencer::readyMade()
{
    enum { quarter, eighth, eighthTriplet, sixteenth };
    static const std::vector<ReadyMade> made {
        { "House", true, 16, sixteenth, 0.0f, {
            "36 X...X...X...X...|39 ....x.......x...|42 o.o.o.o.o.o.o.o.|46 ..x...x...x...x.",
            "36 X...X...X...X..o|39 ....x.......x..?|42 ooo.ooo.ooo.ooo.|46 ..x...x...x...x.|70 .o.o.o.o.o.o.o.o|56 ...x..x....x..?.",
            "39 ....x.......x...|42 x.o.x.o.x.o.x.o.|70 oooooooooooooooo",
            "36 X...X...X...X...|38 ....x..o.o..xxXX|46 ..x...x...x...x.|45 ........x..x....|49 X..............." } },
        { "Deep House", true, 16, sixteenth, 0.25f, {
            "36 X...X...X...X...|37 ...x..x....x..o.|42 .o.o.o.o.o.o.o.o|46 ..x...x...x...x.|39 ....x.......x...",
            "36 X...X...X...X.o.|37 ..x..x...x..x..?|42 oo.ooo.ooo.ooo.o|46 ..x...x...x...x.|39 ....x.......x...|63 ...o....o..o....|64 ......x.......x.",
            "37 ...x..x....x..o.|42 .o.o.o.o.o.o.o.o|63 o..o....o..o..o.",
            "36 X...X...X.X.XX.X|39 ....x..x....x.xx|46 ..x...x...x...x." } },
        { "Techno", true, 16, sixteenth, 0.0f, {
            "36 X...X...X...X...|42 ooxoooxoooxoooxo|39 ....x.......x...",
            "36 X...X...X...X...|46 ..X...X...X...X.|42 oo.ooo.ooo.ooo.o|37 ...x..x..x..x..x|51 x.x.x.x.x.x.x.x.",
            "42 ooxoooxoooxoooxo|41 x..x..x...x..x..|37 ...x..x..x..x..x",
            "36 X...X...X...X.X.|41 ........x.x.....|45 ..........x.xx..|48 ............x.xx|46 ..X...X...X...X." } },
        { "Electro", true, 16, sixteenth, 0.0f, {
            "36 X.....X...X.....|38 ....X.......X...|42 x.x.x.xxx.x.x.xx|56 ...o..o....o....",
            "36 X..x..X...X..x..|38 ....X.......X..o|42 x.xxx.xxx.xxx.xx|46 ..............x.|56 x..x..x..x..x.x.",
            "36 X.....X.........|42 x.x.x.x.x.x.x.x.|39 ....x.......x...",
            "36 X..X..X..X..X.X.|38 ....X..x.x..XXXX|39 ............xxxx|64 x..x....x..x....|63 ..x..x....x..x.." } },
        { "Boom Bap", true, 16, sixteenth, 0.4f, {
            "36 X......x..X.....|38 ....X.......X...|42 x.x.x.x.x.x.x.x.",
            "36 X..o...x..X..o..|38 ....X..o.o..X..o|42 x.x.xxx.x.x.x.x.|46 ..............x.",
            "36 X.........X.....|37 ....x.......x...|42 x...x...x...x...",
            "36 X......x..X.X...|38 ....X..o....XoXX|42 x.x.x.x.x.x.....|45 ..........x.x...|41 .............x.x" } },
        { "Trap", true, 32, sixteenth, 0.0f, {
            "36 X.....X.........X..X......X.....|39 ........X...............X.......|42 x.x.x.x.x.x.xxxxx.x.x.x.x.xxx.x.|46 ..............x.................",
            "36 X..X......X.....X.....X..X......|39 ........X...............X......?|42 x.xxx.x.x.xxx.x.x.x.xxxxx.x.x.xx|56 ......o...........o.............",
            "39 ........X...............X.......|42 x...x...x...x...x...x...x...x...",
            "36 X.....X.........X..X..X.X.......|39 ........X...............X...X.X.|38 ....................o.o.x.x.XXXX|42 x.x.x.x.x.x.xxxxxxxxxxxx........" } },
        { "Drum and Bass", true, 32, sixteenth, 0.0f, {
            "36 X.........X.....X.........X.....|38 ....X.......X.......X.......X...|42 x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.",
            "36 X.........X.....X..X......X.....|38 ....X..o.o..X.......X..o.o..X..o|42 x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.|46 ......................x.........",
            "42 x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.|37 ....x.......x.......x.......x...",
            "36 X.........X.....X..X..X.........|38 ....X..o.o..X..o....X.x.XxXxXXXX|42 x.x.x.x.x.x.x.x.x.x.x.x.........|49 X..............................." } },
        { "Breakbeat", true, 16, sixteenth, 0.15f, {
            "36 X.X.......XX....|38 ....X..o.o..X..o|42 x.x.x.x.x.x.x.x.",
            "36 X.X....x..X.....|38 ....X..o.o....X.|42 x.x.x.x.x.x.x...|46 ..............x.",
            "38 ....X..o.o..X..o|51 x.x.x.x.x.x.x.x.",
            "36 X.X.......X.....|38 ....X..oxxooXxXX|48 ........x.......|45 ..........x.....|41 ............x.x." } },
        { "Disco", true, 16, sixteenth, 0.0f, {
            "36 X...X...X...X...|38 ....X.......X...|42 x.o.x.o.x.o.x.o.|46 ..x...x...x...x.",
            "36 X...X...X...X...|38 ....X.......X...|42 xo.oxo.oxo.oxo.o|46 ..x...x...x...x.|56 x...x...x...x...|63 ..x..x....x..x..|64 ...x..x....x..x.",
            "36 X...X...X...X...|42 x.o.x.o.x.o.x.o.|39 ....x.......x...",
            "36 X...X...X...X...|38 ....X...x.xxXxXX|48 ........xx......|45 ..........xx....|46 ..x...x........." } },
        { "Synth Pop", true, 16, sixteenth, 0.0f, {
            "36 X.......X.......|38 ....X.......X...|42 x.x.x.x.x.x.x.x.",
            "36 X.....x.X.......|38 ....X.......X...|39 ....x.......x...|42 xxxxxxxxxxxxxxxx|46 ..............x.",
            "36 X.......X.......|39 ....x.......x...|70 x.x.x.x.x.x.x.x.",
            "36 X.......X.......|38 ....X.......X.XX|48 ........x.x.....|45 ..........x.x...|41 ............x.x." } },
        { "Rock", true, 16, sixteenth, 0.0f, {
            "36 X.......X.x.....|38 ....X.......X...|42 X.x.X.x.X.x.X.x.",
            "36 X.....x.X.x.....|38 ....X.......X...|51 X.x.X.x.X.x.X.x.|49 X...............",
            "36 X.......X.......|37 ....x.......x...|42 x...x...x...x...",
            "36 X.......X...X...|38 ....X...xxxx....|48 ............xx..|41 ..............xx|42 X.x.X.x........." } },
        { "Funk", true, 16, sixteenth, 0.1f, {
            "36 X.x...x...x..x..|38 ....X..o.o..X..o|42 x.x.x.x.x.x.x.x.",
            "36 X..x..x...x..x..|38 ....X..o.o..X.o.|42 xxx.xxxxxxx.xxxx|46 ...x.......x....|56 x...x...x...x...",
            "36 X.x.......x.....|37 ....x..o.o..x..o|42 x.x.x.x.x.x.x.x.",
            "36 X.x...x...x.....|38 ....X..oXooXooXX|42 x.x.x.x.........|46 ..............x." } },
        { "One Drop", true, 16, sixteenth, 0.3f, {
            "36 ........X.......|37 ........x.......|42 x.x.x.x.x.x.x.x.",
            "36 ........X.......|37 ...x....x..x....|42 x.xxx.x.x.xxx.x.|46 ..............x.|64 ......x.......x.|63 ............x...",
            "42 x.x.x.x.x.x.x.x.|63 ....x.......x...",
            "36 ........X.......|37 ........x.......|42 x.x.x.x.........|48 ..........xx....|45 ............xx..|41 ..............xX" } },
        { "Bossa", true, 16, sixteenth, 0.0f, {
            "36 X..xX..xX..xX..x|37 x..x..x...x..x..|42 x.x.x.x.x.x.x.x.",
            "36 X..xX..xX..xX..x|37 x..x...x..x..x..|42 xoxoxoxoxoxoxoxo|63 ..x...x...x...x.",
            "37 x..x..x...x..x..|70 xoxoxoxoxoxoxoxo",
            "36 X..xX..xX..xX...|37 x..x..x.........|48 ........x.x.....|45 ..........x.x...|64 ............x.xx|42 x.x.x.x.x.x.x.x." } },
        { "Jam in Claves", true, 16, sixteenth, 0.0f, {
            "75 x..x..x...x.x...|63 ..x...x...x...x.|64 ...xx......xx...|70 xoxoxoxoxoxoxoxo|36 X.....x.X.....x.",
            "75 x..x..x...x.x...|56 x.x.xx.xx.x.xx.x|63 ..x...x...x...x.|64 ...xx......xx...|36 X.....x.X.....x.|42 ..x...x...x...x.",
            "75 x..x..x...x.x...|70 xoxoxoxoxoxoxoxo",
            "75 x..x..x...x.x...|64 x..x..x.x.x.xxxx|63 .xx.xx.x.x.x....|36 X.....x.X......." } },
        { "Shuffle", true, 12, eighthTriplet, 0.0f, {
            "36 X.....X..x..|38 ...X.....X..|42 x.xx.xx.xx.x",
            "36 X..x..X..x.x|38 ...X.o...X.o|51 x.xx.xx.xx.x",
            "37 ...x.....x..|42 x.xx.xx.xx.x",
            "36 X.....X.....|38 ...X..xxxXXX|42 x.xx.x......|45 .........x.x" } },
        { "Waltz", true, 12, sixteenth, 0.0f, {
            "36 X...........|38 ....x...x...|42 x.x.x.x.x.x.",
            "36 X.....x.....|37 ....x...x...|51 x...x.x.x...",
            "42 x...x...x...",
            "36 X...........|38 ....x.x.xxXX|42 x.x.x......." } },
        { "Acid Bass", false, 16, sixteenth, 0.0f, {
            "36! 36 48~ 36 . 39~ 36 36 48! 36 . 34~ 36 46 48~ 43",
            "36! 36 36 48~ 51 . 36 39 36! . 36 48~ 46 43 39~ 34", nullptr, nullptr } },
        { "Octave Bass", false, 16, sixteenth, 0.0f, {
            "36 . 48 . 36 . 48 . 36 . 48 . 36 . 48 .",
            "36 . 48 . 36 . 48 . 32 . 44 . 34 . 46 .", nullptr, nullptr } },
        { "Offbeat Bass", false, 16, sixteenth, 0.0f, {
            ". . 36 . . . 36 . . . 36 . . . 39 .",
            ". . 36 36 . . 36 36 . . 34 34 . . 39 41", nullptr, nullptr } },
        { "Rolling Bass", false, 16, sixteenth, 0.0f, {
            ". 36 36 36 . 36 36 36 . 36 36 36 . 36 36 36",
            ". 36 36 36 . 36 36 39 . 34 34 34 . 34 41 39", nullptr, nullptr } },
        { "Long Low Notes", false, 32, sixteenth, 0.0f, {
            "36! - - - - - . . 36 - . 43 - - . . 32 - - - - - . . 34 - - - 34~ - 39 -", nullptr, nullptr, nullptr } },
        { "Funk Bass", false, 16, sixteenth, 0.1f, {
            "36! . . 36 . 48 . 46 . 48 . 36 . 39 41 .",
            "36! . 36 . . 43 . 46 48! . 46 . 43 . 41 39", nullptr, nullptr } },
        { "Walking Bass", false, 16, eighth, 0.6f, {
            "36 - 40 - 43 - 45 - 46 - 45 - 43 - 40 -",
            "41 - 45 - 48 - 50 - 51 - 50 - 48 - 45 -",
            "43 - 47 - 50 - 47 - 41 - 45 - 48 - 45 -", nullptr } },
        { "Minor Arpeggio", false, 16, sixteenth, 0.0f, {
            "60 63 67 72 75 72 67 63 60 63 67 72 75 72 67 63",
            "56 60 63 68 72 68 63 60 58 62 65 70 74 70 65 62", nullptr, nullptr } },
        { "Three Against Four", false, 12, sixteenth, 0.0f, {
            "60! . 67 72 . 67 63! . 70 72 . 70", nullptr, nullptr, nullptr } },
        { "Slow Minor Chords", false, 64, sixteenth, 0.0f, {
            "60+63+67 - - - - - - - - - - - - - . . 56+60+63+68 - - - - - - - - - - - - - . . 58+63+67+70 - - - - - - - - - - - - - . . 58+62+65+70 - - - - - - - - - - - - - . .", nullptr, nullptr, nullptr } },
        { "House Chords", false, 16, sixteenth, 0.0f, {
            "60+63+67+70 . . 60+63+67+70 . . 60+63+67+70 . . . 60+63+67+70 . . 58+62+65+69 . .",
            "60+63+67+70 . . 60+63+67+70 . . 60+63+67+70 . 56+60+63+67 . . 56+60+63+67 . . 58+62+65+69 .", nullptr, nullptr } },
        { "Offbeat Chords", false, 16, sixteenth, 0.3f, {
            ". . . . 60+63+67 . . . . . . . 60+63+67 . . .",
            ". . 60+63+67 . . . 60+63+67 . . . 58+62+65 . . . 58+62+65 .", nullptr, nullptr } },
        { "Simple Tune", false, 32, sixteenth, 0.0f, {
            "72 - . 75 - . 79 - - - 77 - 75 - 74 - 72 - . 70 - . 67 - - - 70 - 72 - - -", nullptr, nullptr, nullptr } },
    };
    return made;
}

} // namespace ek
