#include "HeldModule.h"

// The ready-made sounds of the Modelled Brass, Woodwinds and Strings

namespace ek
{
namespace
{
enum { byTouch, byPressure, byWheel, byBreath };
enum { falls = 1, rises = 2 };
constexpr float slurred = 1;
} // namespace

const std::vector<LaterSound>& brassSounds()
{
    enum { trumpet, flugel, horn, trombone, bassBone, euphonium, tuba };
    enum { straight = 1, harmon, cup, plunger, stopped };
    static const std::vector<LaterSound> sounds {
        { "Modelled Brass", "Solo brass", {} },
        { "Lyrical Trumpet", "Solo brass", { { "solo", slurred }, { "vibrato", 14 }, { "edge", 0.42f }, { "swell", 14 } } },
        { "Lead Trumpet", "Solo brass", { { "solo", slurred }, { "edge", 0.85f }, { "tongue", 0.7f }, { "vibrato", 20 }, { "vibratoDelay", 600 }, { "end", falls }, { "fallTime", 420 } } },
        { "Flugelhorn", "Solo brass", { { "instrument", flugel }, { "solo", slurred }, { "vibrato", 8 } } },
        { "Smoky Flugelhorn", "Solo brass", { { "instrument", flugel }, { "solo", slurred }, { "edge", 0.3f }, { "noise", 11 }, { "scoop", 60 }, { "vibrato", 12 }, { "vibratoRate", 85 } } },
        { "French Horn", "Solo brass", { { "instrument", horn }, { "solo", slurred } } },
        { "Hunting Horn", "Solo brass", { { "instrument", horn }, { "edge", 0.95f }, { "tongue", 0.8f }, { "attack", 0.6f } } },
        { "Trombone", "Solo brass", { { "instrument", trombone }, { "solo", slurred }, { "glide", 70 } } },
        { "Sliding Trombone", "Solo brass", { { "instrument", trombone }, { "solo", slurred }, { "glide", 420 }, { "vibrato", 16 }, { "edge", 0.6f } } },
        { "Bass Trombone", "Solo brass", { { "instrument", bassBone }, { "solo", slurred }, { "glide", 60 }, { "edge", 0.7f } } },
        { "Euphonium", "Solo brass", { { "instrument", euphonium }, { "solo", slurred }, { "vibrato", 12 } } },
        { "Tuba", "Solo brass", { { "instrument", tuba }, { "solo", slurred } } },
        { "Oompah Tuba", "Solo brass", { { "instrument", tuba }, { "swell", -70 }, { "swellTime", 260 }, { "tongue", 0.9f }, { "attack", 0.6f }, { "release", 90 } } },

        { "Harmon Mute Ballad", "Muted brass", { { "mute", harmon }, { "solo", slurred }, { "noise", 5 }, { "vibrato", 9 }, { "edge", 0.4f } } },
        { "Straight Mute", "Muted brass", { { "mute", straight }, { "tongue", 0.7f } } },
        { "Cup Mute Trombone", "Muted brass", { { "instrument", trombone }, { "mute", cup }, { "solo", slurred }, { "glide", 80 }, { "vibrato", 14 } } },
        { "Plunger on the Wheel", "Muted brass", { { "instrument", trombone }, { "mute", plunger }, { "solo", slurred }, { "growl", 0.35f }, { "scoop", 90 }, { "glide", 90 } } },
        { "Growling Plunger", "Muted brass", { { "mute", plunger }, { "muted", 0.6f }, { "solo", slurred }, { "growl", 0.8f }, { "growlSpeed", 62 }, { "scoop", 120 }, { "vibrato", 26 } } },
        { "Hand-stopped Horn", "Muted brass", { { "instrument", horn }, { "mute", stopped }, { "edge", 0.75f } } },
        { "Muted Section", "Muted brass", { { "mute", cup }, { "players", 4 }, { "spread", 0.8f } } },

        { "Trumpet Section", "Brass sections", { { "players", 4 }, { "edge", 0.6f }, { "tongue", 0.6f } } },
        { "Trombone Section", "Brass sections", { { "instrument", trombone }, { "players", 4 }, { "edge", 0.6f } } },
        { "Horns in the Hills", "Brass sections", { { "instrument", horn }, { "players", 6 }, { "swell", 22 }, { "swellTime", 2200 }, { "spread", 0.9f }, { "release", 420 } } },
        { "Big Band Shout", "Brass sections", { { "other", trombone }, { "blend", 0.4f }, { "players", 5 }, { "edge", 0.95f }, { "tongue", 0.9f }, { "attack", 0.6f }, { "end", falls }, { "fallTime", 520 }, { "spread", 0.9f } } },
        { "Soul Horns", "Brass sections", { { "other", trombone }, { "blend", 0.3f }, { "players", 3 }, { "swell", -45 }, { "swellTime", 320 }, { "tongue", 0.8f }, { "attack", 0.55f }, { "edge", 0.75f }, { "release", 90 } } },
        { "Stab and Swell", "Brass sections", { { "players", 5 }, { "from", byWheel }, { "edge", 0.8f }, { "spread", 0.8f } } },
        { "Low Brass", "Brass sections", { { "instrument", bassBone }, { "other", tuba }, { "blend", 0.4f }, { "players", 5 }, { "edge", 0.65f }, { "spread", 0.8f } } },
        { "Brass Chorale", "Brass sections", { { "instrument", euphonium }, { "other", horn }, { "blend", 0.5f }, { "players", 3 }, { "attack", 1.8f }, { "release", 380 }, { "swell", 12 } } },
        { "Film Score Brass", "Brass sections", { { "instrument", horn }, { "other", trombone }, { "blend", 0.6f }, { "players", 8 }, { "edge", 0.9f }, { "swell", 35 }, { "swellTime", 1500 }, { "attack", 2 }, { "release", 600 }, { "spread", 1 } } },
        { "Rising Fanfare", "Brass sections", { { "players", 3 }, { "end", rises }, { "fallTime", 260 }, { "edge", 0.75f }, { "tongue", 0.8f } } },
        { "Village Band", "Brass sections", { { "instrument", flugel }, { "other", euphonium }, { "blend", 0.3f }, { "players", 5 }, { "apart", 27 }, { "loose", 75 }, { "human", 1 } } },

        { "Blown by Breath Controller", "Brass to blow", { { "from", byBreath }, { "solo", slurred }, { "attack", 0.3f }, { "edge", 0.65f } } },
        { "Glass Trumpet", "Impossible brass", { { "size", 12 }, { "edge", 0.1f }, { "attack", 5 }, { "release", 1200 }, { "vibrato", 10 } } },
        { "Giant's Horn", "Impossible brass", { { "instrument", tuba }, { "size", -10 }, { "growl", 0.5f }, { "growlSpeed", 24 }, { "edge", 1 }, { "attack", 2.5f }, { "release", 900 } } },
        { "Swarm of Trombones", "Impossible brass", { { "instrument", trombone }, { "players", 8 }, { "apart", 50 }, { "loose", 120 }, { "glide", 900 }, { "solo", slurred }, { "human", 1 }, { "spread", 1 } } },
        { "Brass Clouds", "Impossible brass", { { "instrument", horn }, { "other", flugel }, { "blend", 0.5f }, { "players", 8 }, { "attack", 14 }, { "release", 2600 }, { "edge", 0.3f }, { "apart", 16 }, { "spread", 1 } } },
    };
    return sounds;
}

const std::vector<LaterSound>& woodwindSounds()
{
    enum { flute, piccolo, altoFlute, recorder, pipes, clarinet, bassClarinet, oboe, cor, bassoon, soprano, alto, tenor, baritone };
    static const std::vector<LaterSound> sounds {
        { "Modelled Woodwinds", "Flutes", { { "vibrato", 16 } } },
        { "Solo Flute", "Flutes", { { "solo", slurred }, { "vibrato", 24 }, { "swell", 12 } } },
        { "Breathy Jazz Flute", "Flutes", { { "solo", slurred }, { "noise", 13 }, { "over", 0.35f }, { "growl", 0.3f }, { "growlSpeed", 88 }, { "scoop", 70 }, { "tongue", 0.8f } } },
        { "Overblown Flute", "Flutes", { { "over", 1 }, { "noise", 9 }, { "tongue", 1 }, { "solo", slurred } } },
        { "Flutter-tongued Flute", "Flutes", { { "growl", 0.75f }, { "growlSpeed", 25 }, { "noise", 5 } } },
        { "Alto Flute", "Flutes", { { "instrument", altoFlute }, { "solo", slurred }, { "vibrato", 18 } } },
        { "Piccolo", "Flutes", { { "instrument", piccolo }, { "vibrato", 12 } } },
        { "Recorder", "Flutes", { { "instrument", recorder }, { "tongue", 0.6f } } },
        { "Recorder Consort", "Flutes", { { "instrument", recorder }, { "players", 4 }, { "apart", 14 }, { "spread", 0.8f }, { "size", -5 } } },
        { "Pan Pipes", "Flutes", { { "instrument", pipes }, { "tongue", 1 }, { "vibrato", 12 } } },
        { "Mountain Pipes", "Flutes", { { "instrument", pipes }, { "solo", slurred }, { "scoop", 130 }, { "vibrato", 34 }, { "noise", 5 }, { "tongue", 1 }, { "release", 500 } } },
        { "Flute Choir", "Flutes", { { "players", 6 }, { "vibrato", 12 }, { "attack", 1.7f }, { "release", 420 }, { "spread", 0.9f } } },

        { "Clarinet", "Clarinets", { { "instrument", clarinet }, { "solo", slurred } } },
        { "Klezmer Clarinet", "Clarinets", { { "instrument", clarinet }, { "solo", slurred }, { "scoop", 180 }, { "vibrato", 38 }, { "vibratoRate", 118 }, { "vibratoDelay", 160 }, { "edge", 0.75f }, { "glide", 60 }, { "end", falls }, { "fallTime", 220 } } },
        { "Clarinet Smear", "Clarinets", { { "instrument", clarinet }, { "solo", slurred }, { "glide", 700 }, { "edge", 0.65f } } },
        { "Bass Clarinet", "Clarinets", { { "instrument", bassClarinet }, { "solo", slurred }, { "keys", 0.5f } } },
        { "Clarinet Section", "Clarinets", { { "instrument", clarinet }, { "players", 4 }, { "spread", 0.7f }, { "release", 260 } } },

        { "Oboe", "Double reeds", { { "instrument", oboe }, { "solo", slurred }, { "vibrato", 14 } } },
        { "English Horn", "Double reeds", { { "instrument", cor }, { "solo", slurred }, { "vibrato", 16 }, { "swell", 14 } } },
        { "Bassoon", "Double reeds", { { "instrument", bassoon }, { "solo", slurred } } },
        { "Grumpy Bassoon", "Double reeds", { { "instrument", bassoon }, { "swell", -60 }, { "swellTime", 220 }, { "attack", 0.5f }, { "tongue", 1 }, { "release", 70 }, { "edge", 0.75f } } },
        { "Snake Charmer", "Double reeds", { { "instrument", oboe }, { "solo", slurred }, { "edge", 1 }, { "size", 4 }, { "vibrato", 45 }, { "scoop", 110 }, { "glide", 110 } } },
        { "Double Reed Band", "Double reeds", { { "instrument", oboe }, { "other", bassoon }, { "blend", 0.4f }, { "players", 4 }, { "apart", 13 }, { "spread", 0.8f } } },

        { "Soprano Sax", "Saxophones", { { "instrument", soprano }, { "solo", slurred }, { "vibrato", 16 }, { "scoop", 45 } } },
        { "Alto Sax", "Saxophones", { { "instrument", alto }, { "solo", slurred }, { "vibrato", 17 }, { "scoop", 40 } } },
        { "Tenor Sax", "Saxophones", { { "instrument", tenor }, { "solo", slurred }, { "vibrato", 15 }, { "scoop", 40 } } },
        { "Late Night Tenor", "Saxophones", { { "instrument", tenor }, { "solo", slurred }, { "noise", 15 }, { "edge", 0.25f }, { "scoop", 110 }, { "vibrato", 30 }, { "vibratoRate", 85 }, { "vibratoDelay", 700 }, { "release", 300 } } },
        { "Growling Tenor", "Saxophones", { { "instrument", tenor }, { "solo", slurred }, { "growl", 0.7f }, { "growlSpeed", 78 }, { "edge", 0.9f }, { "scoop", 80 }, { "vibrato", 24 } } },
        { "Honking Baritone", "Saxophones", { { "instrument", baritone }, { "solo", slurred }, { "edge", 0.85f }, { "tongue", 0.9f }, { "growl", 0.25f }, { "keys", 0.6f } } },
        { "Baritone Sax", "Saxophones", { { "instrument", baritone }, { "solo", slurred }, { "vibrato", 10 } } },
        { "Sax Section", "Saxophones", { { "instrument", alto }, { "other", tenor }, { "blend", 0.5f }, { "players", 5 }, { "vibrato", 12 }, { "edge", 0.65f }, { "spread", 0.85f } } },
        { "Swing Saxes", "Saxophones", { { "instrument", alto }, { "other", clarinet }, { "blend", 0.35f }, { "players", 5 }, { "vibrato", 30 }, { "scoop", 60 }, { "loose", 34 }, { "spread", 0.8f } } },

        { "Reeds by Breath Controller", "Winds to blow", { { "instrument", tenor }, { "from", byBreath }, { "solo", slurred }, { "attack", 0.3f }, { "scoop", 20 } } },
        { "Whole Wind Band", "Winds to blow", { { "instrument", clarinet }, { "other", flute }, { "blend", 0.4f }, { "players", 8 }, { "attack", 1.6f }, { "spread", 1 }, { "release", 380 } } },
        { "Bottle Choir", "Impossible winds", { { "instrument", pipes }, { "size", -9 }, { "players", 6 }, { "attack", 3 }, { "release", 700 }, { "spread", 1 }, { "noise", 4 } } },
        { "Half Flute, Half Reed", "Impossible winds", { { "other", oboe }, { "blend", 0.5f }, { "vibrato", 16 } } },
        { "Paper Reeds", "Impossible winds", { { "instrument", soprano }, { "size", 11 }, { "growl", 0.5f }, { "growlSpeed", 140 }, { "edge", 1 } } },
        { "Fog over the Reeds", "Impossible winds", { { "instrument", bassClarinet }, { "other", altoFlute }, { "blend", 0.5f }, { "players", 8 }, { "attack", 16 }, { "release", 2600 }, { "noise", 10 }, { "spread", 1 }, { "apart", 14 } } },
    };
    return sounds;
}

const std::vector<LaterSound>& bowedSounds()
{
    enum { violin, viola, cello, bass };
    enum { shortBow = 1, tremolo, plucked, harmonic };
    static const std::vector<LaterSound> sounds {
        { "Modelled Strings", "String sections", { { "players", 6 }, { "spread", 0.8f }, { "release", 420 } } },
        { "Solo Violin", "Solo strings", { { "solo", slurred }, { "vibrato", 28 } } },
        { "Tender Violin", "Solo strings", { { "solo", slurred }, { "mute", 1 }, { "attack", 2 }, { "vibrato", 20 }, { "vibratoDelay", 600 }, { "swell", 15 } } },
        { "Fiddle", "Solo strings", { { "vibrato", 0 }, { "tongue", 0.9f }, { "attack", 0.35f }, { "edge", 0.75f }, { "weight", 0.55f }, { "scoop", 45 }, { "release", 160 } } },
        { "Cafe Violin", "Solo strings", { { "solo", slurred }, { "vibrato", 52 }, { "vibratoDelay", 90 }, { "glide", 190 }, { "scoop", 70 }, { "edge", 0.7f } } },
        { "Solo Viola", "Solo strings", { { "instrument", viola }, { "solo", slurred }, { "vibrato", 26 } } },
        { "Solo Cello", "Solo strings", { { "instrument", cello }, { "solo", slurred }, { "vibrato", 28 }, { "glide", 65 } } },
        { "Cello up Close", "Solo strings", { { "instrument", cello }, { "solo", slurred }, { "weight", 0.7f }, { "noise", 5 }, { "tongue", 0.8f }, { "vibrato", 20 }, { "edge", 0.65f } } },
        { "Bowed Bass", "Solo strings", { { "instrument", bass }, { "solo", slurred }, { "vibrato", 12 } } },
        { "Early Music Viol", "Solo strings", { { "instrument", viola }, { "other", cello }, { "blend", 0.5f }, { "vibrato", 0 }, { "place", 0.36f }, { "edge", 0.35f } } },
        { "Two-string Fiddle", "Solo strings", { { "solo", slurred }, { "size", 5 }, { "edge", 0.85f }, { "glide", 160 }, { "vibrato", 40 }, { "scoop", 90 }, { "noise", 6 } } },

        { "Violins", "String sections", { { "players", 8 }, { "spread", 0.9f }, { "release", 480 } } },
        { "Violas", "String sections", { { "instrument", viola }, { "players", 6 }, { "spread", 0.7f }, { "release", 480 } } },
        { "Cellos", "String sections", { { "instrument", cello }, { "players", 6 }, { "spread", 0.7f }, { "release", 520 } } },
        { "Double Basses", "String sections", { { "instrument", bass }, { "players", 4 }, { "spread", 0.5f }, { "release", 480 } } },
        { "Muted Strings", "String sections", { { "players", 8 }, { "mute", 1 }, { "attack", 1.8f }, { "spread", 0.9f }, { "release", 700 } } },
        { "Slow Strings", "String sections", { { "instrument", viola }, { "other", violin }, { "blend", 0.5f }, { "players", 8 }, { "attack", 6 }, { "release", 1500 }, { "spread", 1 } } },
        { "Swelling Strings", "String sections", { { "players", 8 }, { "swell", 55 }, { "swellTime", 2600 }, { "touch", 0.4f }, { "attack", 3 }, { "release", 900 }, { "spread", 0.9f } } },
        { "Strings on the Wheel", "String sections", { { "instrument", viola }, { "players", 7 }, { "from", byWheel }, { "spread", 0.9f }, { "release", 600 } } },
        { "Quartet", "String sections", { { "instrument", viola }, { "players", 3 }, { "apart", 6 }, { "spread", 0.7f }, { "vibrato", 18 } } },
        { "Seventies Disco Strings", "String sections", { { "players", 7 }, { "attack", 0.6f }, { "end", rises }, { "fallTime", 210 }, { "edge", 0.75f }, { "spread", 1 }, { "vibrato", 34 } } },
        { "School Orchestra", "String sections", { { "players", 8 }, { "apart", 34 }, { "loose", 100 }, { "human", 1 }, { "weight", 0.6f }, { "vibrato", 8 } } },
        { "Straight and Glassy", "String sections", { { "players", 6 }, { "vibrato", 0 }, { "place", 0.24f }, { "edge", 0.3f }, { "attack", 2.5f }, { "release", 900 }, { "spread", 0.9f } } },

        { "Tremolo Strings", "Strokes", { { "stroke", tremolo }, { "players", 7 }, { "spread", 0.9f } } },
        { "Shivering at the Bridge", "Strokes", { { "stroke", tremolo }, { "players", 7 }, { "place", 0.93f }, { "speed", 13 }, { "edge", 0.7f }, { "spread", 1 } } },
        { "Low Tremolo", "Strokes", { { "instrument", cello }, { "other", bass }, { "blend", 0.4f }, { "stroke", tremolo }, { "players", 6 }, { "speed", 9 }, { "spread", 0.8f } } },
        { "Short Bows", "Strokes", { { "stroke", shortBow }, { "players", 6 }, { "tongue", 0.8f }, { "spread", 0.8f }, { "loose", 12 } } },
        { "Cello Ostinato", "Strokes", { { "instrument", cello }, { "stroke", shortBow }, { "players", 5 }, { "tongue", 1 }, { "weight", 0.6f }, { "edge", 0.7f }, { "loose", 10 }, { "spread", 0.6f } } },
        { "Plucked Violins", "Strokes", { { "stroke", plucked }, { "players", 6 }, { "spread", 0.8f }, { "loose", 14 }, { "release", 700 } } },
        { "Plucked Cello", "Strokes", { { "instrument", cello }, { "stroke", plucked }, { "release", 1200 } } },
        { "Plucked Orchestra", "Strokes", { { "instrument", viola }, { "other", bass }, { "blend", 0.35f }, { "stroke", plucked }, { "players", 8 }, { "loose", 24 }, { "spread", 1 }, { "release", 1000 } } },
        { "Walking Bass", "Strokes", { { "instrument", bass }, { "stroke", plucked }, { "release", 260 }, { "tongue", 0.7f }, { "edge", 0.6f } } },
        { "Harmonics", "Strokes", { { "stroke", harmonic }, { "players", 4 }, { "vibrato", 6 }, { "attack", 2 }, { "release", 800 }, { "spread", 0.8f } } },
        { "Scraped at the Bridge", "Strokes", { { "place", 1 }, { "weight", 0.9f }, { "edge", 0.85f }, { "vibrato", 0 } } },

        { "Bow by Breath Controller", "Strings to blow", { { "from", byBreath }, { "solo", slurred }, { "vibrato", 26 }, { "attack", 0.4f } } },
        { "Violin the Size of a House", "Impossible strings", { { "size", -12 }, { "solo", slurred }, { "glide", 120 }, { "vibrato", 34 }, { "release", 700 } } },
        { "Matchbox Fiddle", "Impossible strings", { { "size", 12 }, { "edge", 0.6f }, { "attack", 0.5f }, { "vibrato", 12 } } },
        { "Rusty Hinge", "Impossible strings", { { "growl", 0.9f }, { "growlSpeed", 34 }, { "weight", 1 }, { "place", 0.85f }, { "human", 1 }, { "scoop", 160 }, { "vibrato", 0 } } },
        { "Horizon", "Impossible strings", { { "instrument", cello }, { "other", violin }, { "blend", 0.5f }, { "players", 8 }, { "attack", 18 }, { "release", 2800 }, { "apart", 17 }, { "place", 0.3f }, { "spread", 1 } } },
        { "Thousand Slides", "Impossible strings", { { "players", 8 }, { "solo", slurred }, { "glide", 1300 }, { "loose", 120 }, { "apart", 45 }, { "stroke", tremolo }, { "spread", 1 } } },
    };
    return sounds;
}

} // namespace ek
