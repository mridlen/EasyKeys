#include "Speech.h"
#include <map>

namespace ek::speech
{

static constexpr const char* names[numSounds] {
    "AA", "AE", "AH", "AO", "AW", "AX", "AY", "EH", "ER", "EY", "IH", "IY", "OW", "OY", "UH", "UW",
    "B", "CH", "D", "DH", "F", "G", "HH", "JH", "K", "L", "M", "N", "NG", "P", "R", "S", "SH", "T", "TH", "V", "W", "Y", "Z", "ZH" };

const char* nameOf (Sound s) { return names[s]; }

const Shape& shapeOf (Sound s)
{
    // The vowels are near what G. Peterson and H. Barney measured (JASA 24, 1952)
    static constexpr Shape shapes[numSounds] {
        { 730, 1090, 2440, 730, 1090, 2440, 1, 0, 0, 0, 170, false, false },   // AA
        { 660, 1720, 2410, 660, 1720, 2410, 1, 0, 0, 0, 170, false, false },   // AE
        { 640, 1190, 2390, 640, 1190, 2390, 1, 0, 0, 0, 120, false, false },   // AH
        { 570, 840, 2410, 570, 840, 2410, 1, 0, 0, 0, 170, false, false },     // AO
        { 720, 1230, 2450, 430, 900, 2300, 1, 0, 0, 0, 210, false, false },    // AW
        { 500, 1400, 2400, 500, 1400, 2400, 1, 0, 0, 0, 75, false, false },    // AX
        { 710, 1150, 2450, 350, 2050, 2650, 1, 0, 0, 0, 210, false, false },   // AY
        { 530, 1840, 2480, 530, 1840, 2480, 1, 0, 0, 0, 130, false, false },   // EH
        { 490, 1300, 1650, 490, 1300, 1650, 1, 0, 0, 0, 160, false, false },   // ER
        { 470, 1930, 2550, 310, 2200, 2850, 1, 0, 0, 0, 180, false, false },   // EY
        { 390, 1990, 2550, 390, 1990, 2550, 1, 0, 0, 0, 110, false, false },   // IH
        { 280, 2270, 3000, 270, 2300, 3010, 1, 0, 0, 0, 150, false, false },   // IY
        { 530, 950, 2350, 370, 780, 2250, 1, 0, 0, 0, 190, false, false },     // OW
        { 550, 850, 2400, 370, 1950, 2550, 1, 0, 0, 0, 220, false, false },    // OY
        { 440, 1020, 2240, 440, 1020, 2240, 1, 0, 0, 0, 110, false, false },   // UH
        { 310, 900, 2240, 300, 820, 2240, 1, 0, 0, 0, 160, false, false },     // UW
        { 230, 850, 2200, 0, 0, 0, 0.22f, 0.12f, 900, 1200, 60, true, false },     // B
        { 260, 1850, 2500, 0, 0, 0, 0, 0.75f, 3000, 1800, 95, true, false },       // CH
        { 240, 1750, 2650, 0, 0, 0, 0.22f, 0.3f, 4200, 3000, 55, true, false },    // D
        { 280, 1350, 2550, 0, 0, 0, 0.55f, 0.06f, 5500, 5000, 55, false, false },  // DH
        { 260, 1100, 2150, 0, 0, 0, 0, 0.2f, 5000, 7000, 95, false, false },       // F
        { 240, 1900, 2350, 0, 0, 0, 0.22f, 0.3f, 2000, 900, 60, true, false },     // G
        { 500, 1500, 2500, 0, 0, 0, 0, 0, 0, 0, 70, false, false },                // HH
        { 260, 1850, 2500, 0, 0, 0, 0.35f, 0.55f, 2900, 1800, 75, true, false },   // JH
        { 260, 1900, 2350, 0, 0, 0, 0, 0.6f, 2000, 900, 75, true, false },         // K
        { 350, 1150, 2750, 0, 0, 0, 0.7f, 0, 0, 0, 65, false, false },             // L
        { 260, 1050, 2200, 0, 0, 0, 0.5f, 0, 0, 0, 75, false, true },              // M
        { 260, 1600, 2600, 0, 0, 0, 0.5f, 0, 0, 0, 70, false, true },              // N
        { 260, 2050, 2700, 0, 0, 0, 0.5f, 0, 0, 0, 80, false, true },              // NG
        { 240, 850, 2200, 0, 0, 0, 0, 0.3f, 900, 1200, 80, true, false },          // P
        { 330, 1150, 1520, 0, 0, 0, 0.75f, 0, 0, 0, 70, false, false },            // R
        { 280, 1700, 2600, 0, 0, 0, 0, 0.7f, 6800, 2600, 110, false, false },      // S
        { 280, 1900, 2500, 0, 0, 0, 0, 0.75f, 3000, 1700, 110, false, false },     // SH
        { 250, 1750, 2650, 0, 0, 0, 0, 0.6f, 4800, 3000, 75, true, false },        // T
        { 280, 1350, 2550, 0, 0, 0, 0, 0.13f, 6000, 6000, 90, false, false },      // TH
        { 260, 1100, 2150, 0, 0, 0, 0.55f, 0.08f, 4500, 6000, 65, false, false },  // V
        { 290, 640, 2200, 0, 0, 0, 0.75f, 0, 0, 0, 65, false, false },             // W
        { 270, 2250, 3000, 0, 0, 0, 0.75f, 0, 0, 0, 60, false, false },            // Y
        { 280, 1700, 2600, 0, 0, 0, 0.45f, 0.4f, 6800, 2600, 85, false, false },   // Z
        { 280, 1900, 2500, 0, 0, 0, 0.45f, 0.45f, 3000, 1700, 85, false, false } }; // ZH
    return shapes[s];
}

static std::vector<Sound> named (const juce::String& text)
{
    std::vector<Sound> v;
    for (auto t : juce::StringArray::fromTokens (text.toUpperCase().retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZ "), " ", {}))
        for (int i = 0; i < numSounds; ++i) if (t == names[i]) v.push_back ((Sound) i);
    return v;
}

namespace
{
/** Common words that don't sound as they are spelt. */
const std::map<juce::String, const char*>& exceptions()
{
    static const std::map<juce::String, const char*> words {
        { "a", "AX" }, { "i", "AY" }, { "the", "DH AX" }, { "of", "AX V" }, { "to", "T UW" }, { "too", "T UW" }, { "two", "T UW" }, { "do", "D UW" }, { "does", "D AH Z" },
        { "done", "D AH N" }, { "doing", "D UW IH NG" }, { "who", "HH UW" }, { "whose", "HH UW Z" }, { "you", "Y UW" }, { "your", "Y AO R" }, { "youre", "Y AO R" }, { "youth", "Y UW TH" },
        { "are", "AA R" }, { "was", "W AH Z" }, { "were", "W ER" }, { "is", "IH Z" }, { "his", "HH IH Z" }, { "has", "HH AE Z" }, { "as", "AE Z" }, { "have", "HH AE V" }, { "give", "G IH V" },
        { "live", "L IH V" }, { "love", "L AH V" }, { "loves", "L AH V Z" }, { "lover", "L AH V ER" }, { "above", "AX B AH V" }, { "come", "K AH M" }, { "some", "S AH M" }, { "one", "W AH N" }, { "once", "W AH N S" },
        { "none", "N AH N" }, { "gone", "G AO N" }, { "said", "S EH D" }, { "says", "S EH Z" }, { "again", "AX G EH N" }, { "been", "B IH N" }, { "they", "DH EY" }, { "their", "DH EH R" }, { "there", "DH EH R" },
        { "where", "W EH R" }, { "what", "W AH T" }, { "want", "W AA N T" }, { "watch", "W AA CH" }, { "water", "W AO T ER" }, { "why", "W AY" }, { "be", "B IY" }, { "he", "HH IY" }, { "she", "SH IY" }, { "me", "M IY" }, { "we", "W IY" },
        { "my", "M AY" }, { "by", "B AY" }, { "eye", "AY" }, { "eyes", "AY Z" }, { "could", "K UH D" }, { "would", "W UH D" }, { "should", "SH UH D" }, { "put", "P UH T" }, { "push", "P UH SH" }, { "pull", "P UH L" }, { "full", "F UH L" },
        { "good", "G UH D" }, { "foot", "F UH T" }, { "blood", "B L AH D" }, { "from", "F R AH M" }, { "into", "IH N T UW" }, { "only", "OW N L IY" }, { "over", "OW V ER" }, { "other", "AH DH ER" }, { "mother", "M AH DH ER" },
        { "brother", "B R AH DH ER" }, { "father", "F AA DH ER" }, { "people", "P IY P AX L" }, { "any", "EH N IY" }, { "many", "M EH N IY" }, { "every", "EH V R IY" }, { "very", "V EH R IY" }, { "heart", "HH AA R T" }, { "head", "HH EH D" },
        { "dead", "D EH D" }, { "heaven", "HH EH V AX N" }, { "heavy", "HH EH V IY" }, { "ready", "R EH D IY" }, { "bread", "B R EH D" }, { "breath", "B R EH TH" }, { "great", "G R EY T" }, { "break", "B R EY K" }, { "world", "W ER L D" }, { "word", "W ER D" },
        { "words", "W ER D Z" }, { "work", "W ER K" }, { "working", "W ER K IH NG" }, { "earth", "ER TH" }, { "heard", "HH ER D" }, { "learn", "L ER N" }, { "friend", "F R EH N D" }, { "through", "TH R UW" }, { "though", "DH OW" }, { "thought", "TH AO T" },
        { "enough", "IH N AH F" }, { "rough", "R AH F" }, { "tough", "T AH F" }, { "cough", "K AO F" }, { "laugh", "L AE F" }, { "move", "M UW V" }, { "prove", "P R UW V" }, { "lose", "L UW Z" }, { "shoe", "SH UW" }, { "music", "M Y UW Z IH K" },
        { "machine", "M AX SH IY N" }, { "machines", "M AX SH IY N Z" }, { "police", "P AX L IY S" }, { "computer", "K AX M P Y UW T ER" }, { "computers", "K AX M P Y UW T ER Z" }, { "robot", "R OW B AA T" }, { "robots", "R OW B AA T S" }, { "radio", "R EY D IY OW" }, { "future", "F Y UW CH ER" },
        { "human", "HH Y UW M AX N" }, { "electric", "IH L EH K T R IH K" }, { "electronic", "IH L EH K T R AA N IH K" }, { "digital", "D IH JH IH T AX L" }, { "keys", "K IY Z" }, { "easy", "IY Z IY" }, { "piano", "P IY AE N OW" }, { "daisy", "D EY Z IY" },
        { "answer", "AE N S ER" }, { "crazy", "K R EY Z IY" }, { "baby", "B EY B IY" }, { "lady", "L EY D IY" }, { "tomorrow", "T UW M AA R OW" }, { "sorrow", "S AA R OW" }, { "today", "T UW D EY" }, { "together", "T UW G EH DH ER" }, { "tonight", "T UW N AY T" }, { "sure", "SH UH R" },
        { "sugar", "SH UH G ER" }, { "ocean", "OW SH AX N" }, { "island", "AY L AX N D" }, { "hour", "AW ER" }, { "our", "AW ER" }, { "hours", "AW ER Z" }, { "honest", "AA N AX S T" }, { "body", "B AA D IY" }, { "money", "M AH N IY" }, { "honey", "HH AH N IY" }, { "nothing", "N AH TH IH NG" },
        { "something", "S AH M TH IH NG" }, { "color", "K AH L ER" }, { "colour", "K AH L ER" }, { "month", "M AH N TH" }, { "front", "F R AH N T" }, { "young", "Y AH NG" }, { "country", "K AH N T R IY" }, { "double", "D AH B AX L" }, { "touch", "T AH CH" }, { "wonder", "W AH N D ER" },
        { "both", "B OW TH" }, { "most", "M OW S T" }, { "post", "P OW S T" }, { "ghost", "G OW S T" }, { "don't", "D OW N T" }, { "won't", "W OW N T" }, { "can't", "K AE N T" }, { "i'm", "AY M" }, { "it's", "IH T S" }, { "i'll", "AY L" }, { "i've", "AY V" }, { "you're", "Y AO R" },
        { "let's", "L EH T S" }, { "that's", "DH AE T S" }, { "what's", "W AH T S" }, { "oh", "OW" }, { "ooh", "UW" }, { "ah", "AA" }, { "aah", "AA" }, { "la", "L AA" }, { "na", "N AA" }, { "da", "D AA" }, { "ba", "B AA" }, { "ha", "HH AA" }, { "yeah", "Y AE" }, { "doo", "D UW" }, { "dah", "D AA" }, { "bah", "B AA" }, { "mmm", "M AX M" }, { "hmm", "HH AX M" },
        { "hello", "HH AX L OW" }, { "goodbye", "G UH D B AY" }, { "welcome", "W EH L K AX M" }, { "beautiful", "B Y UW T IH F AX L" }, { "bury", "B EH R IY" }, { "busy", "B IH Z IY" }, { "woman", "W UH M AX N" }, { "women", "W IH M AX N" }, { "child", "CH AY L D" }, { "children", "CH IH L D R AX N" }, { "wild", "W AY L D" }, { "mind", "M AY N D" },
        { "find", "F AY N D" }, { "kind", "K AY N D" }, { "behind", "B IH HH AY N D" }, { "climb", "K L AY M" }, { "sign", "S AY N" }, { "zero", "Z IH R OW" }, { "four", "F AO R" }, { "seven", "S EH V AX N" }, { "eight", "EY T" }, { "hundred", "HH AH N D R AX D" }, { "use", "Y UW Z" }, { "used", "Y UW Z D" }, { "please", "P L IY Z" },
        { "because", "B IH K AO Z" }, { "always", "AO L W EY Z" }, { "alive", "AX L AY V" }, { "alone", "AX L OW N" }, { "away", "AX W EY" }, { "about", "AX B AW T" }, { "around", "AX R AW N D" }, { "across", "AX K R AO S" }, { "hallelujah", "HH AE L AX L UW Y AX" }, { "amen", "AA M EH N" }, { "gloria", "G L AO R IY AX" },
        { "bicycle", "B AY S IH K AX L" }, { "built", "B IH L T" }, { "half", "HH AE F" }, { "walk", "W AO K" }, { "talk", "T AO K" }, { "listen", "L IH S AX N" }, { "castle", "K AE S AX L" }, { "whole", "HH OW L" }, { "bear", "B EH R" }, { "wear", "W EH R" }, { "tear", "T EH R" }, { "door", "D AO R" }, { "floor", "F L AO R" }, { "poor", "P UH R" },
        { "this", "DH IH S" }, { "that", "DH AE T" }, { "than", "DH AE N" }, { "then", "DH EH N" }, { "these", "DH IY Z" }, { "those", "DH OW Z" }, { "them", "DH EH M" }, { "thus", "DH AH S" }, { "yes", "Y EH S" }, { "us", "AH S" }, { "bus", "B AH S" }, { "gas", "G AE S" }, { "and", "AE N D" }, { "so", "S OW" }, { "go", "G OW" }, { "no", "N OW" }, { "going", "G OW IH NG" }, { "changing", "CH EY N JH IH NG" }, { "singer", "S IH NG ER" }, { "singers", "S IH NG ER Z" }, { "ringer", "R IH NG ER" }, { "danger", "D EY N JH ER" }, { "stranger", "S T R EY N JH ER" }, { "angel", "EY N JH AX L" }, { "angels", "EY N JH AX L Z" }, { "every", "EH V R IY" }, { "ago", "AX G OW" }, { "also", "AO L S OW" } };
    return words;
}

/** One rule: letters, with what must stand before and after them, and what they sound like. The signs are those that
    H. Elovitz and others used for theirs (Naval Research Laboratory, 1976); the rules are our own.
    # one or more vowels, : any consonants or none, ^ one consonant, + one of e i y, a space for the end of the word,
    % an ending (e, es, ed, er, ers, ing, ely), . a consonant with voice, & a hissing one (s c g z x j ch sh) */
struct Rule { const char *before, *letters, *after, *sounds; };

const std::vector<Rule>& rules()
{
    static const std::vector<Rule> all {
        { "", "'", "", "" },
        // A
        { " ", "a", " ", "AX" }, { "", "augh", "", "AO" }, { "", "au", "", "AO" }, { "", "aw", "", "AO" }, { "", "air", "", "EH R" }, { "", "ai", "", "EY" }, { "", "ay", "", "EY" },
        { "", "are", " ", "EH R" }, { "", "arr", "", "AE R" }, { "", "ar", "#", "EH R" }, { " w", "ar", "", "AO R" }, { "", "ar", " ", "AA R" }, { "", "ar", "", "AA R" },
        { "#:", "ally", " ", "AX L IY" }, { "#:", "al", " ", "AX L" }, { "", "alk", "", "AO K" }, { "", "all", "", "AO L" }, { "", "al", "^", "AO L" }, { "", "able", " ", "EY B AX L" },
        { "", "ange", "", "EY N JH" }, { "#:", "age", " ", "IH JH" }, { "", "aste", "", "EY S T" }, { " :", "a", "^le ", "EY" }, { "", "a", "^%", "EY" }, { "", "a", "^i#", "EY" }, { "", "a", "tion", "EY" }, { " w", "a", "", "AA" }, { "qu", "a", "", "AA" },
        { " :", "a", " ", "AA" }, { "", "a", " ", "AX" }, { " ", "a", "^#", "AX" }, { "", "aa", "", "AA" }, { "", "ah", "", "AA" }, { "", "a", "", "AE" },
        // B
        { "m", "b", " ", "" }, { "", "bb", "", "B" }, { "", "b", "", "B" },
        // C
        { "", "chr", "", "K R" }, { "", "ch", "^", "K" }, { "", "tch", "", "CH" }, { "", "ch", "", "CH" }, { "", "cious", "", "SH AX S" }, { "", "cial", "", "SH AX L" }, { "", "cian", "", "SH AX N" }, { "", "ck", "", "K" }, { "s", "c", "+", "" }, { "", "cc", "+", "K S" }, { "", "cc", "", "K" }, { "", "c", "+", "S" }, { "", "c", "", "K" },
        // D
        { "", "dge", "", "JH" }, { "", "dd", "", "D" }, { "", "d", "", "D" },
        // E
        { "#:", "e", " ", "" }, { " :", "e", " ", "IY" }, { "#:t", "ed", " ", "AX D" }, { "#:d", "ed", " ", "AX D" }, { "#:.", "ed", " ", "D" }, { "#:", "ed", " ", "T" }, { "#:&", "es", " ", "AX Z" }, { "#:.", "es", " ", "Z" }, { "#:", "es", " ", "S" },
        { "#:", "ely", " ", "L IY" }, { "#:", "eful", "", "F AX L" }, { "#:", "ement", "", "M AX N T" }, { "", "eigh", "", "EY" }, { "", "ei", "", "IY" }, { "", "ear", "^", "ER" }, { "", "ear", "", "IH R" }, { "", "eer", "", "IH R" }, { "", "ere", " ", "IH R" }, { "", "eau", "", "OW" }, { "", "ead", "", "EH D" }, { "", "ea", "", "IY" }, { "", "ee", "", "IY" },
        { "", "err", "", "EH R" }, { "#:", "er", " ", "ER" }, { "", "er", "#", "EH R" }, { "", "er", "", "ER" }, { " ", "eve", "", "IY V" }, { "", "ew", "", "UW" }, { "", "ey", " ", "IY" }, { "", "ey", "", "EY" }, { "", "eu", "", "UW" }, { "#:", "en", " ", "AX N" }, { "#:", "el", " ", "AX L" }, { "#:", "ent", " ", "AX N T" }, { "#:", "ence", " ", "AX N S" }, { "#:", "et", " ", "AX T" },
        { "", "e", "^% ", "IY" }, { " r", "e", "^#", "IY" }, { " b", "e", "^#", "IH" }, { " d", "e", "^#", "IH" }, { "", "e", "", "EH" },
        // F G H
        { "", "ff", "", "F" }, { "", "f", "", "F" },
        { " ", "gh", "", "G" }, { "", "gh", "", "" }, { " ", "gn", "", "N" }, { "", "gn", " ", "N" }, { "", "gg", "", "G" }, { " ", "g", "i^", "G" }, { " ", "ge", "t", "G EH" }, { "", "g", "+", "JH" }, { "", "gu", "+", "G" }, { "", "g", "", "G" },
        { "", "h", "#", "HH" }, { "", "h", "", "" },
        // I
        { "", "igh", "", "AY" }, { "", "ign", " ", "AY N" }, { "", "ind", " ", "AY N D" }, { "", "ild", " ", "AY L D" }, { "", "ique", "", "IY K" }, { " :", "ie", " ", "AY" }, { " :", "ied", " ", "AY D" }, { " :", "ies", " ", "AY Z" }, { "", "ied", " ", "IY D" }, { "", "ies", " ", "IY Z" }, { "", "ier", " ", "IY ER" }, { "", "ie", "", "IY" }, { "", "ire", "", "AY ER" }, { "", "ir", "#", "IH R" }, { "", "ir", "", "ER" }, { "#:", "ing", "", "IH NG" }, { "#:", "ism", " ", "IH Z AX M" }, { "#:", "ible", " ", "AX B AX L" },
        { "", "i", "^le ", "AY" }, { "", "i", "^% ", "AY" }, { " :", "i", " ", "AY" }, { "", "i", " ", "IY" }, { " :", "i", "#", "AY" }, { "", "ia", "", "IY AX" }, { "", "io", "", "IY OW" }, { "", "iu", "", "IY AX" }, { "", "i", "", "IH" },
        // J K L M
        { "", "j", "", "JH" }, { " ", "kn", "", "N" }, { "", "kk", "", "K" }, { "", "k", "", "K" },
        { "", "ll", "", "L" }, { "^", "le", " ", "AX L" }, { "^", "les", " ", "AX L Z" }, { "^", "led", " ", "AX L D" }, { "", "l", "", "L" }, { "", "mm", "", "M" }, { "", "mb", " ", "M" }, { "", "m", "", "M" },
        // N
        { "", "nging", "", "NG IH NG" }, { "", "nger", " ", "NG G ER" }, { "", "ng", " ", "NG" }, { "", "ng", "+", "N JH" }, { "", "ng", "", "NG G" }, { "", "nk", "", "NG K" }, { "", "nn", "", "N" }, { "", "n", "", "N" },
        // O
        { "", "ould", "", "UH D" }, { "", "ough", "t", "AO" }, { "", "ough", "", "OW" }, { "", "ous", " ", "AX S" }, { "", "our", " ", "AO R" }, { "", "ound", "", "AW N D" }, { "", "oup", "", "UW P" }, { "", "ou", "", "AW" }, { "", "ook", "", "UH K" }, { "", "ood", " ", "UH D" }, { "", "oor", "", "AO R" }, { "", "oo", "", "UW" }, { "", "oy", "", "OY" }, { "", "oi", "", "OY" }, { "", "oar", "", "AO R" }, { "", "oa", "", "OW" }, { "", "oe", "", "OW" },
        { " :", "ow", " ", "OW" }, { " :", "ow", "s ", "OW" }, { "#:", "ow", " ", "OW" }, { "", "own", " ", "AW N" }, { "", "ow", "", "AW" }, { " w", "or", "", "ER" }, { "#:", "or", " ", "ER" }, { "", "ore", "", "AO R" }, { "", "or", "", "AO R" }, { "", "old", "", "OW L D" }, { "", "oll", " ", "OW L" }, { "", "olk", "", "OW K" }, { "", "olt", "", "OW L T" }, { "#:", "on", " ", "AX N" }, { "#:", "om", " ", "AX M" }, { "", "ong", "", "AO NG" }, { "", "oth", "er", "AH DH" }, { "", "oss", "", "AO S" }, { "", "ost", " ", "AO S T" }, { "", "off", "", "AO F" },
        { "", "o", "^% ", "OW" }, { "", "o", "^i", "OW" }, { "", "o", " ", "OW" }, { " :", "o", "^# ", "OW" }, { "", "o", "#", "OW" }, { "", "o", "", "AA" },
        // P Q R
        { "", "ph", "", "F" }, { " ", "psy", "", "S AY" }, { " ", "pn", "", "N" }, { "", "pp", "", "P" }, { "", "p", "", "P" }, { "", "que", " ", "K" }, { "", "qu", "", "K W" }, { "", "q", "", "K" }, { "", "rr", "", "R" }, { "", "rh", "", "R" }, { "", "r", "", "R" },
        // S
        { "", "sch", "", "S K" }, { "", "sh", "", "SH" }, { "#", "sion", "", "ZH AX N" }, { "", "sion", "", "SH AX N" }, { "", "ssion", "", "SH AX N" }, { "#", "sure", "", "ZH ER" }, { "", "ss", "", "S" }, { "#", "se", " ", "Z" }, { "#", "s", "#", "Z" }, { "#:&", "s", " ", "AX Z" }, { "#:.", "s", " ", "Z" }, { "#", "s", " ", "Z" }, { "", "s", "", "S" },
        // T
        { "", "tion", "", "SH AX N" }, { "", "tial", "", "SH AX L" }, { "", "tious", "", "SH AX S" }, { "#", "ture", "", "CH ER" }, { "", "ther", " ", "DH ER" }, { "#", "the", " ", "DH" }, { "", "thing", "", "TH IH NG" }, { "", "th", "", "TH" }, { "", "tt", "", "T" }, { "s", "t", "le ", "" }, { "", "t", "", "T" },
        // U
        { "", "uy", "", "AY" }, { "", "ui", "", "UW" }, { "", "ue", " ", "UW" }, { "", "ue", "", "UW" }, { "", "ure", " ", "Y UH R" }, { "", "ur", "", "ER" }, { "", "ush", "", "AH SH" }, { "#:", "ul", " ", "AX L" }, { "#:", "um", " ", "AX M" }, { "#:", "us", " ", "AX S" }, { " ", "u", "ni", "Y UW" }, { " ", "un", "", "AH N" }, { "r", "u", "^%", "UW" }, { "l", "u", "^%", "UW" }, { "j", "u", "^%", "UW" }, { "s", "u", "^%", "UW" }, { "t", "u", "^%", "UW" }, { "d", "u", "^%", "UW" }, { "", "u", "^% ", "Y UW" }, { "", "u", " ", "UW" }, { " :", "u", "^i", "UW" }, { " :", "u", "^o", "UW" }, { "", "u", "", "AH" },
        // V W X Y Z
        { "", "vv", "", "V" }, { "", "v", "", "V" }, { " ", "wr", "", "R" }, { "", "who", "", "HH UW" }, { "", "wh", "", "W" }, { "#", "w", " ", "" }, { "", "w", "", "W" }, { " ", "x", "", "Z" }, { "", "x", "", "K S" },
        { " ", "you", "", "Y UW" }, { " ", "y", "", "Y" }, { " :", "y", " ", "AY" }, { "#:", "y", " ", "IY" }, { "", "y", "^% ", "AY" }, { " :", "y", "^#", "AY" }, { "", "y", "", "IH" }, { "", "zz", "", "Z" }, { "", "z", "", "Z" },
    };
    return all;
}

bool isVowelLetter (juce::juce_wchar c) { return juce::String ("aeiouy").containsChar (c); }
bool isConsonant (juce::juce_wchar c) { return c >= 'a' && c <= 'z' && ! isVowelLetter (c); }

/** Whether what stands before `at` fits, read from the end. */
bool fitsBefore (const char* pattern, const juce::String& w, int at)
{
    for (int p = (int) std::strlen (pattern) - 1; p >= 0; --p)
    {
        const auto c = at > 0 ? w[at - 1] : (juce::juce_wchar) 0;
        switch (pattern[p])
        {
            case '#': if (! isVowelLetter (c)) return false; while (at > 0 && isVowelLetter (w[at - 1])) --at; break;
            case ':': while (at > 0 && isConsonant (w[at - 1])) --at; break;
            case '^': if (! isConsonant (c)) return false; --at; break;
            case '.': if (! (juce::String ("bdvgjlmnrwz").containsChar (c) || isVowelLetter (c))) return false; --at; break;
            case '&': if (! juce::String ("scgzxj").containsChar (c) && ! (c == 'h' && at > 1 && juce::String ("cs").containsChar (w[at - 2]))) return false; --at; break;
            default:  if (c != (juce::juce_wchar) pattern[p]) return false; --at; break;
        }
    }
    return true;
}

bool fitsAfter (const char* pattern, const juce::String& w, int at)
{
    for (; *pattern != 0; ++pattern)
    {
        const auto c = at < w.length() ? w[at] : (juce::juce_wchar) 0;
        switch (*pattern)
        {
            case '#': if (! isVowelLetter (c)) return false; while (at < w.length() && isVowelLetter (w[at])) ++at; break;
            case ':': while (at < w.length() && isConsonant (w[at])) ++at; break;
            case '^': if (! isConsonant (c)) return false; ++at; break;
            case '+': if (c != 'e' && c != 'i' && c != 'y') return false; ++at; break;
            case '%':
            {
                auto found = false;
                for (auto* ending : { "ers ", "ely ", "ing ", "ing", "es ", "ed ", "er ", "e " })
                    if (w.substring (at).startsWith (ending)) { at += (int) juce::String (ending).trim().length(); found = true; break; }
                if (! found) return false;
                break;
            }
            default: if (c != (juce::juce_wchar) *pattern) return false; ++at; break;
        }
    }
    return true;
}

std::vector<Sound> byRules (const juce::String& word)
{
    const auto w = " " + word + " ";
    std::vector<Sound> v;
    for (int at = 1; at < w.length() - 1;)
    {
        auto used = 1;
        for (const auto& r : rules())
        {
            const auto length = (int) std::strlen (r.letters);
            if (w.substring (at, at + length) != r.letters || ! fitsBefore (r.before, w, at) || ! fitsAfter (r.after, w, at + length)) continue;
            for (auto s : named (r.sounds)) v.push_back (s);
            used = length;
            break;
        }
        at += used;
    }
    return v;
}

/** Groups that a syllable can begin with. */
bool canBegin (const std::vector<Sound>& s, size_t from, size_t to)
{
    if (to - from <= 1) return to == from || s[from] != NG;
    const auto a = s[from], b = s[from + 1];
    const auto glides = b == L || b == R || b == W || b == Y;
    if (to - from == 3) return a == S && (b == P || b == T || b == K) && (s[from + 2] == R || s[from + 2] == L || s[from + 2] == W || s[from + 2] == Y);
    if (to - from > 3) return false;
    if (a == S) return b == P || b == T || b == K || b == M || b == N || b == L || b == W;
    if (b == L) return a == P || a == B || a == K || a == G || a == F;
    if (b == R) return a == P || a == B || a == T || a == D || a == K || a == G || a == F || a == TH || a == SH;
    if (b == W) return a == T || a == D || a == K || a == G || a == TH;
    return glides && b == Y && a != R && a != L && a != W;
}

juce::String numberInWords (juce::int64 n)
{
    static const juce::StringArray small { "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen" };
    static const juce::StringArray tens { "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety" };
    if (n < 20) return small[(int) n];
    if (n < 100) return tens[(int) (n / 10)] + (n % 10 != 0 ? " " + small[(int) (n % 10)] : juce::String());
    if (n < 1000) return small[(int) (n / 100)] + " hundred" + (n % 100 != 0 ? " " + numberInWords (n % 100) : juce::String());
    if (n < 1000000) return numberInWords (n / 1000) + " thousand" + (n % 1000 != 0 ? " " + numberInWords (n % 1000) : juce::String());
    return numberInWords (n / 1000000) + " million" + (n % 1000000 != 0 ? " " + numberInWords (n % 1000000) : juce::String());
}
} // namespace

std::vector<Sound> soundsOf (const juce::String& word)
{
    if (word.startsWithChar ('[')) return named (word);
    auto w = word.toLowerCase().replaceCharacter (0x2019, '\'').retainCharacters ("abcdefghijklmnopqrstuvwxyz'").trimCharactersAtEnd ("'").trimCharactersAtStart ("'");
    if (const auto it = exceptions().find (w); it != exceptions().end()) return named (it->second);
    // A plain ending on a word that is known
    if (w.length() > 3 && w.endsWithChar ('s') && ! w.endsWith ("ss"))
        if (const auto it = exceptions().find (w.dropLastCharacters (1).trimCharactersAtEnd ("'")); it != exceptions().end())
        {
            auto v = named (it->second);
            const auto last = v.back();
            v.push_back (last == P || last == T || last == K || last == F || last == TH ? S : Z);
            return v;
        }
    return byRules (w);
}

namespace
{
/** Words that are spelt alike and sound different, told apart by the word before them ("have read", "a live show") or, failing
    that, the one after. What else there is falls to the list and the rules, which have the commoner sound. */
const char* byContext (const juce::String& word, const juce::String& before, const juce::String& after)
{
    static const auto among = [] (const char* list, const juce::String& w) { return w.isNotEmpty() && (" " + juce::String (list) + " ").contains (" " + w + " "); };
    static constexpr auto verbal = "to can could will would shall should may might must dont don't cant can't wont won't didnt didn't lets let's we you they i ill i'll youll you'll well we'll who please and";
    static constexpr auto article = "a an the my your his her its our their this that these those some any no every";
    static constexpr auto having = "have has had ive i've youve you've weve we've theyve they've was were is are be been being having just never already";
    static constexpr auto things = "music show shows band bands wire wires recording recordings concert concerts set sets album audience broadcast bait stream streams version";

    if (word == "read")   return among (having, before) || among ("he she", before) || after == "yesterday" ? "R EH D" : "R IY D";
    if (word == "live")   return among ("a the go going goes went playing play played plays sing singing recorded", before) || among (things, after) ? "L AY V" : nullptr;
    if (word == "lives")  return among (article, before) || among ("many two three nine all of", before) ? "L AY V Z" : "L IH V Z";
    if (word == "lead")   return among ("of like in with heavy", before) || among ("pipe pipes balloon weight", after) ? "L EH D" : "L IY D";
    if (word == "wind")   return among (verbal, before) && after != "blows" && ! among ("and", before) ? "W AY N D" : among ("it up down", after) ? "W AY N D" : "W IH N D";
    if (word == "tear")   return among (verbal, before) || among ("it down apart up", after) ? "T EH R" : "T IH R";
    if (word == "tears")  return among ("he she it", before) || among ("it down apart up me", after) ? "T EH R Z" : "T IH R Z";
    if (word == "close")  return among (verbal, before) || among ("your the my it that", after) ? "K L OW Z" : among ("so too very be is are was were stay come came get hold keep", before) || after == "to" ? "K L OW S" : nullptr;
    if (word == "use")    return among (article, before) || among ("of in no", before) ? "Y UW S" : "Y UW Z";
    if (word == "used")   return after == "to" ? "Y UW S T" : "Y UW Z D";
    if (word == "bow")    return among ("bows and with violin cello long short tie", before) || among (article, before) ? "B OW" : among (verbal, before) || after == "down" ? "B AW" : nullptr;
    if (word == "minute") return among ("a one the last every each per this any another first", before) || after.isEmpty() ? "M IH N AX T" : nullptr;
    return nullptr;
}
}

std::vector<Syllable> syllablesOf (const juce::String& text)
{
    std::vector<Syllable> all;
    juce::String before; // the last word of the same phrase, in small letters
    const auto length = text.length();
    const auto add = [&all] (const std::vector<Sound>& s, int from, int to)
    {
        const auto first = all.size();
        std::vector<size_t> vowels;
        for (size_t i = 0; i < s.size(); ++i) if (isVowel (s[i])) vowels.push_back (i);
        if (vowels.empty())
        {
            if (s.empty()) return;
            Syllable y; // "psst": what there is, around a hint of a vowel
            for (auto x : s) if (y.numBefore < Syllable::most) y.before[y.numBefore++] = x;
            y.from = from; y.to = to; y.stressed = true;
            all.push_back (y);
        }
        size_t start = 0;
        for (size_t v = 0; v < vowels.size(); ++v)
        {
            Syllable y;
            y.from = from; y.to = to;
            for (auto i = start; i < vowels[v] && y.numBefore < Syllable::most; ++i) y.before[y.numBefore++] = s[i];
            y.vowel = s[vowels[v]];
            auto end = s.size();
            if (v + 1 < vowels.size())
            {
                // As many of the consonants between as can begin a syllable go to the next one
                end = vowels[v] + 1;
                while (end < vowels[v + 1] && ! canBegin (s, end, vowels[v + 1])) ++end;
            }
            for (auto i = vowels[v] + 1; i < end && y.numAfter < Syllable::most; ++i) y.after[y.numAfter++] = s[i];
            start = end;
            all.push_back (y);
        }
        // The first full vowel is the one that is stressed
        for (auto i = first; i < all.size(); ++i) if (all[i].vowel != AX || all.size() == first + 1) { all[i].stressed = true; break; }
        if (all.size() > first) all.back().endsWord = true;
    };

    for (int i = 0; i < length;)
    {
        const auto c = text[i];
        if (c == '[')
        {
            auto end = text.indexOfChar (i, ']');
            if (end < 0) end = length;
            add (named (text.substring (i + 1, end)), i, juce::jmin (length, end + 1));
            i = end + 1;
        }
        else if (juce::CharacterFunctions::isDigit (c))
        {
            auto end = i;
            while (end < length && juce::CharacterFunctions::isDigit (text[end])) ++end;
            const auto digits = text.substring (i, end);
            const auto words = digits.length() > 9 ? juce::String() : numberInWords (digits.getLargeIntValue());
            for (auto w : juce::StringArray::fromTokens (words, " ", {})) add (soundsOf (w), i, end);
            before = "many"; // "3 lives"
            i = end;
        }
        else if (juce::CharacterFunctions::isLetter (c) || c == '\'' || c == 0x2019)
        {
            auto end = i;
            while (end < length && (juce::CharacterFunctions::isLetter (text[end]) || text[end] == '\'' || text[end] == 0x2019)) ++end;
            // The word after it, if nothing but space is between
            auto from = end;
            while (from < length && text[from] == ' ') ++from;
            auto to = from;
            while (to < length && (juce::CharacterFunctions::isLetter (text[to]) || text[to] == '\'')) ++to;
            const auto word = text.substring (i, end).toLowerCase();
            const auto* sounds = byContext (word, before, text.substring (from, to).toLowerCase());
            add (sounds != nullptr ? named (sounds) : soundsOf (word), i, end);
            before = word.replaceCharacter (0x2019, '\'');
            i = end;
        }
        else
        {
            if (c == '~' && ! all.empty())
            {
                Syllable y = all.back();
                y.carriesOn = true; y.numBefore = 0; y.from = i; y.to = i + 1;
                all.back().numAfter = 0; // the end of the word is sung on the last of its notes
                all.push_back (y);
            }
            if ((c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?' || c == '\n') && ! all.empty()) { all.back().endsPhrase = true; all.back().asks = c == '?'; before.clear(); }
            ++i;
        }
        if (all.size() > 1000) break;
    }
    return all;
}

} // namespace ek::speech
