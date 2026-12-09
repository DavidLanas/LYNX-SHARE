// Round 190wc: "LYNX Groove", the seed-driven drum engine (core/LynxGroove.h). The golden hashes come from CAJA Groove
// Maschine's own engine (core/src/pattern.rs with core/data/genres.json) run over the same cases: they lock the port to
// the original, so a change in the tables, the draws, the mods or the humanisation shows up here.
#include "core/LynxGroove.h"
#include "core/LynxGrooveSong.h"
#include "core/LynxGrooveController.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lyngroovetest
{
std::uint64_t fnv64 (const std::string& bytes)
{
    std::uint64_t h = 1469598103934665603ull;
    for (const auto c : bytes)
    {
        h ^= (std::uint64_t) (unsigned char) c;
        h *= 1099511628211ull;
    }
    return h;
}

std::string canonical (const lynx::lyngroove::Pattern& p)
{
    std::string out;
    for (int piece = 0; piece < lynx::lyngroove::pieceCount; ++piece)
        for (int i = 0; i < p.steps(); ++i)
            if (const auto& c = p.cell[(std::size_t) piece][(std::size_t) i]; c.on())
            {
                out += std::to_string (piece) + "," + std::to_string (i) + "," + std::to_string (c.velocity) + ","
                       + (c.ghost ? "1" : "0") + ";";
            }
    return out;
}

std::string canonicalHits (const std::vector<lynx::lyngroove::Hit>& hits)
{
    std::string out;
    for (const auto& h : hits)
        out += std::to_string (h.tick) + "," + std::to_string (h.duration) + "," + std::to_string (h.note) + ","
               + std::to_string (h.velocity) + "," + std::to_string (h.piece) + ";";
    return out;
}

const lynx::lyngroove::GenreSet& genres()
{
    static const auto set = lynx::lyngroove::GenreSet::builtin();
    return set;
}

lynx::lyngroove::Spec specOf (const char* genreId, std::string seed, int bars = 2, int density = 50, int accent = 50,
                              std::uint32_t mods = 0)
{
    lynx::lyngroove::Spec s;
    s.genre = genres().indexOf (genreId);
    s.seed = std::move (seed);
    s.bars = bars;
    s.density = density;
    s.accent = accent;
    s.mods = mods;
    return s;
}

int countPiece (const lynx::lyngroove::Pattern& p, int piece)
{
    int n = 0;
    for (int i = 0; i < p.steps(); ++i)
        if (p.cell[(std::size_t) piece][(std::size_t) i].on())
            ++n;
    return n;
}

int countGhosts (const lynx::lyngroove::Pattern& p)
{
    int n = 0;
    for (int piece = 0; piece < lynx::lyngroove::pieceCount; ++piece)
        for (int i = 0; i < p.steps(); ++i)
            if (const auto& c = p.cell[(std::size_t) piece][(std::size_t) i]; c.on() && c.ghost)
                ++n;
    return n;
}

// A genre of the test's own: one piece, every step at `probability`, no swing or humanisation unless asked.
std::string customGenre (int probability, int swing, int human, int velocity = 100)
{
    std::string p;
    for (int i = 0; i < lynx::lyngroove::stepsPerBar; ++i)
        p += (i == 0 ? "" : ",") + std::to_string (probability);
    return "Test|test|Test|100|" + std::to_string (swing) + "|" + std::to_string (human) + "|standard|0|kick:"
           + std::to_string (velocity) + ":" + p + "\n";
}
} // namespace lyngroovetest

TEST (lyngroove190wc_builtin_data)
{
    using namespace lynx::lyngroove;
    const auto& set = lyngroovetest::genres();
    CHECK (set.genres.size() == 53u);
    CHECK (set.families().size() == 7u);
    CHECK (set.families().front() == "Soul y R&B");
    CHECK (set.find ("trap") != nullptr && set.indexOf ("trap") >= 0);
    CHECK (set.find ("no such genre") == nullptr && set.indexOf ("no such genre") == -1);
    CHECK (set.at (9999).id == set.genres.back().id); // clamped, like CAJA's get()
    CHECK (pieceCount == 25 && pieceIndex ("ch") == closedHat && pieceIndex ("pandereta") == tambourine);
    CHECK (pieceIndex ("nope") == -1);
    CHECK (pieceInfo (kick).id == std::string ("kick") && pieceInfo (kick).note == 36);
    CHECK (pieceInfo (shaker).note == 44 && pieceInfo (egg).note == 48 && pieceInfo (tambourine).note == 60);

    int minPieces = 99, maxPieces = 0, minBpm = 999, maxBpm = 0, minSwing = 999, maxSwing = 0, minHuman = 999, maxHuman = 0;
    for (const auto& g : set.genres)
    {
        int n = 0;
        for (const auto& p : g.pieces)
            if (p)
            {
                ++n;
                for (const auto v : p->probability)
                    CHECK (v <= 100);
            }
        CHECK (n >= 4);
        minPieces = std::min (minPieces, n);
        maxPieces = std::max (maxPieces, n);
        minBpm = std::min (minBpm, g.bpm);
        maxBpm = std::max (maxBpm, g.bpm);
        minSwing = std::min (minSwing, g.swing);
        maxSwing = std::max (maxSwing, g.swing);
        minHuman = std::min (minHuman, g.human);
        maxHuman = std::max (maxHuman, g.human);
        CHECK (g.piece (kick) != nullptr);
        CHECK (! g.id.empty() && ! g.name.empty() && ! g.family.empty());
    }
    CHECK (minPieces == 4 && maxPieces == 10);
    CHECK (minBpm == 66 && maxBpm == 180);
    CHECK (minSwing == 0 && maxSwing == 80);
    CHECK (minHuman == 6 && maxHuman == 34);
    for (std::size_t i = 0; i < set.genres.size(); ++i)
        for (std::size_t j = i + 1; j < set.genres.size(); ++j)
            CHECK (set.genres[i].id != set.genres[j].id);

    std::string error = "x";
    const auto again = GenreSet::fromText (builtinGenreText(), &error);
    CHECK (again.has_value() && again->genres.size() == set.genres.size() && error.empty());
}

// CAJA Groove Maschine, same cases and the same canonical form: pattern hash, hits on the grid, then the performance
// (swing + humanisation) hash. A mismatch means this port is no longer the original engine.
TEST (lyngroove190wc_caja_golden)
{
    using namespace lynx::lyngroove;
    struct Row
    {
        const char* genre;
        const char* seed;
        std::uint32_t mods;
        int bars, density, accent;
        std::uint64_t patternHash, hitHash;
        int on, hitCount;
    };
    static const Row rows[] = {
        { "funk", "1", 0, 2, 50, 50, 0x92862091d960ffc2ull, 0x2d38dc391a5e6057ull, 51, 51 },
        { "funk", "lyngroove", 0, 2, 50, 50, 0x26d9bfe4f900cac0ull, 0x7484e4d18a7cfb5eull, 40, 40 },
        { "funk", "1", modGhost, 2, 50, 50, 0xb7298898ea7c97f0ull, 0x5f80e283e90757afull, 61, 61 },
        { "trap", "1", 0, 2, 50, 50, 0xdf11ae2cce09edcfull, 0x5b372e459b054dfcull, 36, 36 },
        { "trap", "lyngroove", 0, 4, 70, 50, 0x0ad78e0f1839bfdeull, 0xa7365097b30046e7ull, 70, 70 },
        { "house", "1", 0, 2, 50, 50, 0x1e672add56b18e37ull, 0x6b3467e99450f661ull, 53, 53 },
        { "house", "hola", modCoro, 2, 50, 50, 0x1a6dbb134e6e62f2ull, 0x49a4ce85d0587889ull, 48, 48 },
        { "dembow", "1", 0, 2, 50, 50, 0x4efc6aeeb1f31a0full, 0xa362b7f14aebfd56ull, 30, 30 },
        { "cumbia", "1", 0, 2, 50, 50, 0x41f44c84ef41f2cfull, 0xe3fb00b5f893b458ull, 33, 33 },
        { "rock", "1", 0, 2, 50, 50, 0xda24ea5e0fe6418bull, 0x0c5f480105bb17e1ull, 28, 28 },
        { "bossa", "1", 0, 2, 50, 50, 0xba7d21cbe8ba70ffull, 0xe59f8cff535d8bf6ull, 42, 42 },
        { "dnb", "1", 0, 2, 50, 50, 0x84d418b80e3b34dbull, 0xaca108e4b4342d77ull, 32, 32 },
        { "techno", "1", modFill | modHalfTime, 4, 35, 80, 0x6ae1848cff5bd223ull, 0xf228e697fab43fc2ull, 64, 64 },
        { "amapiano", "1", modVerso, 2, 20, 50, 0x988b5e9bd3aa1ddfull, 0x883ff99018e6e150ull, 23, 23 },
        { "salsa32", "1", modSyncopado | modSixteenths, 2, 65, 20, 0x82af9f170e1cb204ull, 0x81d0e4dca9ae78caull, 56, 56 },
        { "jazz", "1", modShuffle, 2, 50, 50, 0x5c3152789615073cull, 0xbf3a6809ed02ff21ull, 21, 21 },
    };
    for (const auto& r : rows)
    {
        const auto spec = lyngroovetest::specOf (r.genre, r.seed, r.bars, r.density, r.accent, r.mods);
        CHECK (spec.genre >= 0);
        const auto pattern = generate (spec, lyngroovetest::genres());
        CHECK (lyngroovetest::fnv64 (lyngroovetest::canonical (pattern)) == r.patternHash);
        CHECK (pattern.countOn() == r.on);
        const auto hits = lynx::lyngroove::hits (pattern, spec, lyngroovetest::genres());
        CHECK (lyngroovetest::fnv64 (lyngroovetest::canonicalHits (hits)) == r.hitHash);
        CHECK ((int) hits.size() == r.hitCount);
    }
}

TEST (lyngroove190wc_seed)
{
    using namespace lynx::lyngroove;
    CHECK (seedFromText ("12345") == 12345u);
    CHECK (seedFromText ("0") == 0u);
    CHECK (seedFromText ("7") == 7u);
    CHECK (seedFromText ("4294967295") != 4294967295u); // 10 digits: FNV-1a, not the number
    CHECK (seedFromText ("hola") != seedFromText ("hola2"));
    CHECK (seedFromText ("") == 2166136261u);           // FNV-1a of nothing

    const auto a = generate (lyngroovetest::specOf ("funk", "lyngroove"), lyngroovetest::genres());
    const auto b = generate (lyngroovetest::specOf ("funk", "lyngroove"), lyngroovetest::genres());
    const auto c = generate (lyngroovetest::specOf ("funk", "lyngroove2"), lyngroovetest::genres());
    CHECK (lyngroovetest::canonical (a) == lyngroovetest::canonical (b));
    CHECK (lyngroovetest::canonical (a) != lyngroovetest::canonical (c));

    const auto r1 = randomSeed(), r2 = randomSeed(), r3 = randomSeed();
    for (const auto r : { r1, r2, r3 })
        CHECK (r >= 100000u && r < 1000000000u);
    CHECK (! (r1 == r2 && r2 == r3));
}

TEST (lyngroove190wc_density_and_bars)
{
    using namespace lynx::lyngroove;
    const auto& set = lyngroovetest::genres();
    const auto sparse = generate (lyngroovetest::specOf ("house", "1", 2, 0), set);
    const auto normal = generate (lyngroovetest::specOf ("house", "1", 2, 50), set);
    const auto dense = generate (lyngroovetest::specOf ("house", "1", 2, 100), set);
    CHECK (sparse.countOn() < normal.countOn());
    CHECK (normal.countOn() < dense.countOn());

    CHECK (generate (lyngroovetest::specOf ("trap", "1", 0), set).bars == 1);
    CHECK (generate (lyngroovetest::specOf ("trap", "1", 99), set).bars == maxBars);
    const auto four = generate (lyngroovetest::specOf ("trap", "1", 4), set);
    CHECK (four.steps() == 64);
    const auto hits = lynx::lyngroove::hits (four, lyngroovetest::specOf ("trap", "1", 4), set);
    for (const auto& h : hits)
        CHECK (h.tick >= 0 && h.tick < 4 * stepsPerBar * sourceTicksPerStep);

    // an out-of-range genre index clamps to the last genre, as in CAJA, and generate() leaves the spec alone
    auto oob = lyngroovetest::specOf ("funk", "1");
    oob.genre = 9999;
    CHECK (lyngroovetest::canonical (generate (oob, set)) == lyngroovetest::canonical (generate (lyngroovetest::specOf (set.genres.back().id.c_str(), "1"), set)));
    CHECK (oob.genre == 9999);
}

TEST (lyngroove190wc_modifiers)
{
    using namespace lynx::lyngroove;
    const auto& set = lyngroovetest::genres();

    // fill: the last bar gets a crash on its first step, toms over its second half, snares on 15 and 16
    const auto fill = generate (lyngroovetest::specOf ("rock", "1", 4, 50, 50, modFill), set);
    CHECK (fill.cell[crash][3 * stepsPerBar].on());
    for (int i = 8; i < 16; ++i)
        CHECK (fill.cell[tomLow][3 * stepsPerBar + i].on() || fill.cell[tomMid][3 * stepsPerBar + i].on()
               || fill.cell[tomHigh][3 * stepsPerBar + i].on());
    CHECK (fill.cell[snare][3 * stepsPerBar + 14].on() && fill.cell[snare][3 * stepsPerBar + 15].on());
    CHECK (! fill.cell[closedHat][3 * stepsPerBar + 8].on()); // the hats give way to the toms

    // half-time: no backbeat snare on 2 and 4 of any bar, a heavy snare on 3
    const auto half = generate (lyngroovetest::specOf ("house", "1", 4, 50, 50, modHalfTime), set);
    for (int bar = 0; bar < 4; ++bar)
    {
        for (const int piece : { snare, snareSoft, clap })
        {
            // (a ghost is left in place: CAJA only takes the full hits away)
            CHECK (! half.cell[piece][bar * 16 + 4].on() || half.cell[piece][bar * 16 + 4].ghost);
            CHECK (! half.cell[piece][bar * 16 + 12].on() || half.cell[piece][bar * 16 + 12].ghost);
        }
        CHECK (half.cell[snare][bar * 16 + 8].on() && half.cell[snare][bar * 16 + 8].velocity >= 116);
    }

    // choke: an open hat silences the closed hats of its step
    const auto choked = generate (lyngroovetest::specOf ("house", "1", 2, 70), set);
    for (int i = 0; i < choked.steps(); ++i)
        if (choked.cell[openHat][i].on() || choked.cell[openHatSoft][i].on())
        {
            CHECK (! choked.cell[closedHat][i].on());
            CHECK (! choked.cell[closedHatSoft][i].on());
        }

    // ghost notes add quiet hits; verse can only take hits away, chorus can only add them
    const auto plain = generate (lyngroovetest::specOf ("funk", "1"), set);
    CHECK (lyngroovetest::countGhosts (generate (lyngroovetest::specOf ("funk", "1", 2, 50, 50, modGhost), set))
           >= lyngroovetest::countGhosts (plain));
    for (const auto& g : set.genres)
    {
        const auto none = generate (lyngroovetest::specOf (g.id.c_str(), "1"), set);
        CHECK (generate (lyngroovetest::specOf (g.id.c_str(), "1", 2, 50, 50, modVerso), set).countOn() <= none.countOn());
        CHECK (generate (lyngroovetest::specOf (g.id.c_str(), "1", 2, 50, 50, modCoro), set).countOn() >= none.countOn());
    }

    // eighths: the hats and the shaker sit on the eighths only
    for (const auto& g : set.genres)
    {
        const auto eighths = generate (lyngroovetest::specOf (g.id.c_str(), "1", 2, 50, 50, modEighths), set);
        for (const int piece : { closedHat, closedHatSoft, shaker })
            for (int i = 1; i < eighths.steps(); i += 2)
                CHECK (! eighths.cell[piece][i].on());
    }
}

TEST (lyngroove190wc_hits)
{
    using namespace lynx::lyngroove;
    const auto& set = lyngroovetest::genres();
    const auto spec = lyngroovetest::specOf ("funk", "lyngroove", 2, 50, 50);
    const auto pattern = generate (spec, set);
    const auto at480 = hits (pattern, spec, set, 480);
    const auto at960 = hits (pattern, spec, set, 960);
    CHECK (! at480.empty() && at480.size() == at960.size());

    int lastTick = -1;
    for (std::size_t i = 0; i < at480.size(); ++i)
    {
        const auto& h = at480[i];
        CHECK (h.tick >= 0 && h.tick < 32 * sourceTicksPerStep);
        CHECK (h.tick >= lastTick);
        lastTick = h.tick;
        CHECK (h.velocity >= 1 && h.velocity <= 127);
        CHECK (h.duration >= 1 && h.piece >= 0 && h.piece < pieceCount && h.note == pieceInfo (h.piece).note);
        CHECK (at960[i].tick == h.tick * 2 && at960[i].duration == h.duration * 2);
    }

    // same pattern and seed: same performance, every time
    CHECK (lyngroovetest::canonicalHits (hits (pattern, spec, set)) == lyngroovetest::canonicalHits (at480));

    // swing on a grid of its own: with swing 100 and no humanisation, the odd steps land 48 ticks late (and 90 more on
    // the shuffle's step 2)
    std::string error;
    const auto one = GenreSet::fromText (lyngroovetest::customGenre (100, 100, 0), &error);
    CHECK (one.has_value());
    if (one)
    {
        auto s = spec;
        s.genre = 0;
        s.seed = "1";
        s.bars = 1;
        const auto grid = generate (s, *one);
        CHECK (grid.countOn() == 16);
        const auto swung = hits (grid, s, *one, 480);
        CHECK (swung.size() == 16);
        if (swung.size() == 16)
            for (int i = 0; i < 16; ++i)
                CHECK (swung[(std::size_t) i].tick == i * sourceTicksPerStep + (i % 2 == 1 ? 48 : 0));

        s.mods = modShuffle;
        const auto shuffled = hits (generate (s, *one), s, *one, 480);
        CHECK (shuffled.size() == 16 && shuffled[2].tick == 2 * sourceTicksPerStep + 90);
    }

    // humanisation: bounded, deterministic, and moved by the seed
    const auto jittered = GenreSet::fromText (lyngroovetest::customGenre (100, 0, 100), &error);
    CHECK (jittered.has_value());
    if (jittered)
    {
        auto s = spec;
        s.genre = 0;
        s.seed = "lyngroove";
        s.bars = 1;
        const auto tatty = hits (generate (s, *jittered), s, *jittered, 480);
        s.seed = "lyngroove";
        auto withoutHuman = GenreSet::fromText (lyngroovetest::customGenre (100, 0, 0), &error);
        const auto steady = withoutHuman ? hits (generate (s, *withoutHuman), s, *withoutHuman, 480)
                                         : std::vector<Hit> {};
        CHECK (tatty.size() == 16 && steady.size() == 16);
        bool moved = false;
        for (int i = 0; i < 16 && (int) tatty.size() == 16 && (int) steady.size() == 16; ++i)
        {
            const auto dt = tatty[(std::size_t) i].tick - i * sourceTicksPerStep;
            const auto dv = (int) tatty[(std::size_t) i].velocity - (int) steady[(std::size_t) i].velocity;
            CHECK (dt >= -18 && dt <= 18);
            CHECK (dv >= -16 && dv <= 16);
            moved = moved || dt != 0 || dv != 0;
        }
        CHECK (moved);
        CHECK (lyngroovetest::canonicalHits (hits (generate (s, *jittered), s, *jittered, 480))
               == lyngroovetest::canonicalHits (tatty));
        s.seed = "lyngroove2";
        CHECK (lyngroovetest::canonicalHits (hits (generate (s, *jittered), s, *jittered, 480))
               != lyngroovetest::canonicalHits (tatty));
    }
}

TEST (lyngroove190wc_text_format)
{
    using namespace lynx::lyngroove;
    std::string error;
    CHECK (! GenreSet::fromText ("not a genre", &error).has_value() && ! error.empty() && error.find ("line 1") == 0);
    CHECK (! GenreSet::fromText ("F|a|A|100|0|0|standard|0|nope:100:1,2,3\n", &error).has_value());
    CHECK (error.find ("unknown piece") != std::string::npos);
    CHECK (! GenreSet::fromText ("F|a|A|100|0|0|standard|0|kick:100:1,2,3\n", &error).has_value());
    CHECK (error.find ("16 probabilities") != std::string::npos);
    CHECK (! GenreSet::fromText ("F|a|A|100|0|0|sideways|0|kick:100:1,2,3\n", &error).has_value());
    CHECK (! GenreSet::fromText ("F|a|A|100|0|0|standard|0|kick:100:50,50,50,50,50,50,50,50,50,50,50,50,50,50,50,50\n"
                                  "F|a|B|100|0|0|standard|0|kick:100:50,50,50,50,50,50,50,50,50,50,50,50,50,50,50,50\n", &error).has_value());
    CHECK (error.find ("duplicate") != std::string::npos);
    CHECK (! GenreSet::fromText ("\n# only a comment\n", &error).has_value());

    const auto custom = GenreSet::fromText (lyngroovetest::customGenre (100, 0, 0), &error);
    CHECK (custom.has_value() && custom->genres.size() == 1 && error.empty());
    if (custom)
    {
        auto s = Spec {};
        s.bars = 1;
        const auto p = generate (s, *custom);
        CHECK (p.countOn() == 16);
        for (int i = 0; i < 16; ++i)
            CHECK (p.cell[kick][i].on() && ! p.cell[kick][i].ghost);
    }

    // every mod has a name, and none of them leaves the mask
    CHECK (modsToText (0).empty());
    for (std::uint32_t bit = 1; bit <= allModifiers; bit <<= 1)
        CHECK (modifierName (bit) != nullptr && ! modsToText (bit).empty());
    CHECK (modifierName (allModifiers) == nullptr);
    CHECK (modsToText (modGhost | modFill) == "ghost notes · fill");
}

// --- phase 1, the Song side (round 190wd): a pattern, its channels and its notes from a Spec -------------------------
TEST (lyngroove190wd_song_apply)
{
    using namespace lynx::lyngroove;
    const auto& set = lyngroovetest::genres();
    const auto spec = lyngroovetest::specOf ("trap", "verano", 2, 55, 60, modFill);

    lynx::Song song;
    song.mixer.resize (5); // master + 4 inserts, like the Loop Starter's test
    const auto patternsBefore = (int) song.patterns.size();
    const auto channelsBefore = (int) song.channels.size();
    const auto p = apply (song, spec, set);
    CHECK (p == patternsBefore && song.currentPattern == p);
    const auto& pattern = song.patterns[(std::size_t) p];
    CHECK (pattern.name == "LYNX Groove #1" && nextPatternName (song) == "LYNX Groove #2");
    CHECK (pattern.grooveGenre == "trap" && pattern.grooveSeed == "verano" && pattern.grooveMods == modFill);
    CHECK (pattern.grooveDensity == 55 && pattern.grooveAccent == 60);
    CHECK (pattern.lengthTicks == (std::int64_t) 2 * stepsPerBar * lynx::ticksPerStep);
    CHECK (song.bpm == 142.0);

    // one channel per piece the pattern uses, on one shared "LYNX Groove" insert, with the piece's drum
    const auto cells = generate (spec, set);
    std::map<int, int> pieceOfChannel;
    for (int ch = channelsBefore; ch < (int) song.channels.size(); ++ch)
    {
        const auto& c = song.channels[(std::size_t) ch];
        int piece = -1;
        for (int i = 0; i < pieceCount; ++i)
            if (c.name == pieceInfo (i).name)
                piece = i;
        CHECK (piece >= 0 && c.instrument == lynx::loopstarter::builtinDrumFor (kitCategory (piece)));
        CHECK (c.samplePath.empty() && c.mixerTrack > 0 && song.mixer[(std::size_t) c.mixerTrack].name == "LYNX Groove");
        pieceOfChannel[ch] = piece;
    }
    CHECK ((int) pieceOfChannel.size() >= 4);
    for (int piece = 0; piece < pieceCount; ++piece)
    {
        bool used = false;
        for (int i = 0; i < cells.steps(); ++i)
            used = used || cells.cell[(std::size_t) piece][(std::size_t) i].on();
        const auto found = std::any_of (pieceOfChannel.begin(), pieceOfChannel.end(), [piece] (const auto& kv) { return kv.second == piece; });
        CHECK (used == found); // a channel for every piece played, none for the rest
    }

    // the notes are hits() at LYNX's PPQ: same count, same starts, the channel of their piece, velocity in 0..1
    const auto performance = hits (cells, spec, set, lynx::ppq);
    CHECK ((int) pattern.notes.size() == (int) performance.size());
    std::vector<char> matched (performance.size(), 0);
    for (const auto& n : pattern.notes)
    {
        const auto it = pieceOfChannel.find (n.channel);
        CHECK (it != pieceOfChannel.end());
        CHECK (n.key == 60 && n.start >= 0 && n.start < pattern.lengthTicks && n.length >= 1);
        bool found = false;
        for (std::size_t i = 0; i < performance.size() && it != pieceOfChannel.end(); ++i)
            if (matched[i] == 0 && performance[i].piece == it->second && performance[i].tick == n.start
                && std::abs ((int) std::lround ((double) n.velocity * 127.0) - performance[i].velocity) <= 1
                && n.length <= performance[i].duration)
            {
                matched[i] = 1;
                found = true;
                break;
            }
        CHECK (found);
    }
    CHECK (std::all_of (matched.begin(), matched.end(), [] (char m) { return m != 0; }));

    // the settings read back: bars from the length, and a plain pattern is not a LYNX Groove pattern
    const auto back = specOf (pattern, set);
    CHECK (back.has_value());
    if (back)
        CHECK (back->genre == spec.genre && back->seed == spec.seed && back->mods == spec.mods && back->density == 55
               && back->accent == 60 && back->bars == 2);
    CHECK (! specOf (lynx::Pattern {}).has_value());

    // a second pattern is #2 and shares the insert
    const auto other = apply (song, lyngroovetest::specOf ("house", "hola", 4), set);
    CHECK (other == p + 1 && song.patterns[(std::size_t) other].name == "LYNX Groove #2");
    CHECK (song.patterns[(std::size_t) other].lengthTicks == (std::int64_t) 4 * stepsPerBar * lynx::ticksPerStep);
    CHECK (song.channels.back().mixerTrack == song.channels[(std::size_t) channelsBefore].mixerTrack);

    // same spec, same song: the same pattern, catalogue and notes
    lynx::Song again;
    again.mixer.resize (5);
    CHECK (apply (again, spec, set) == 0);
    CHECK (again.patterns.front() == song.patterns[(std::size_t) p]);
    CHECK (again.channels.size() == (std::size_t) channelsBefore + pieceOfChannel.size());
    for (std::size_t i = 0; i < pieceOfChannel.size(); ++i)
        CHECK (again.channels[channelsBefore + i].name == song.channels[channelsBefore + i].name
               && again.channels[channelsBefore + i].instrument == song.channels[channelsBefore + i].instrument);
}

TEST (lyngroove190wd_song_library)
{
    using namespace lynx::lyngroove;
    const auto& set = lyngroovetest::genres();

    lynx::loopstarter::Library library;
    library.byCategory["kick"] = { "Drums/Kicks/Kick A.wav", "Drums/Kicks/Kick B.wav" };
    library.byCategory["snare"] = { "Drums/Snares/Snare A.wav" };
    library.byCategory["closed hat"] = { "Drums/Hi Hats/Closed A.wav" };

    const auto spec = lyngroovetest::specOf ("house", "hola", 2);
    ApplyOptions options;
    options.library = &library;
    options.setTempo = false;

    lynx::Song song;
    song.mixer.resize (5);
    song.bpm = 111.0;
    apply (song, spec, set, options);
    CHECK (song.bpm == 111.0); // setTempo off

    bool kickA = false, kickB = false;
    for (const auto& c : song.channels)
    {
        if (c.name == pieceInfo (kick).name || c.name == pieceInfo (kickSoft).name)
        {
            CHECK (c.instrument == lynx::InstrumentKind::sampler && ! c.samplePath.empty());
            kickA = kickA || c.samplePath == "Drums/Kicks/Kick A.wav";
            kickB = kickB || c.samplePath == "Drums/Kicks/Kick B.wav";
        }
        else if (c.name == pieceInfo (snare).name || c.name == pieceInfo (closedHat).name)
            CHECK (c.instrument == lynx::InstrumentKind::sampler && ! c.samplePath.empty());
        if (c.instrument == lynx::InstrumentKind::sampler)
            CHECK (! c.samplePath.empty());
    }
    CHECK (kickA && kickB); // the two kicks do not repeat a sample
    int samplers = 0;
    for (const auto& c : song.channels)
        samplers += c.instrument == lynx::InstrumentKind::sampler ? 1 : 0;
    CHECK (samplers >= 3); // the categories the library has, and those that fall back on them

    // the same library and seed give the same kit
    lynx::Song again;
    again.mixer.resize (5);
    apply (again, spec, set, options);
    CHECK (again.channels.size() == song.channels.size());
    for (std::size_t i = 0; i < song.channels.size(); ++i)
        CHECK (again.channels[i].samplePath == song.channels[i].samplePath);

    // every piece has a LYNX drum category, and a null library stays on the built-in drums
    CHECK (std::string (kitCategory (kick)) == "kick" && std::string (kitCategory (rim)) == "rim");
    CHECK (std::string (kitCategory (tomMid)) == "tom" && std::string (kitCategory (tambourine)) == "shaker");
    CHECK (std::string (kitCategory (congaHigh)) == "hand drums" && std::string (kitCategory (guiro)) == "percussion");
}

// Round 190we: in-place regeneration. Changing the seed, density, accent, modifiers, bars or genre of a LYNX Groove
// pattern rewrites the same pattern (its name, index, clips and channel list follow the beat) and keeps one channel per
// piece, with its own sample and mixer settings.
TEST (lyngroove190we_song_regenerate)
{
    using namespace lynx::lyngroove;
    const auto& set = lyngroovetest::genres();
    const auto spec = lyngroovetest::specOf ("trap", "verano", 2, 55, 60, modFill);

    lynx::Song song;
    song.mixer.resize (5);
    const auto p = apply (song, spec, set);
    const auto patterns = (int) song.patterns.size();
    const auto name = song.patterns[(std::size_t) p].name;
    const auto notes = song.patterns[(std::size_t) p].notes;

    // the channels are the pieces the beat plays, one each, all marked with the pattern
    const auto checkChannels = [&] (const Spec& settings) {
        const auto cells = generate (settings, set);
        std::array<int, pieceCount> rows {};
        rows.fill (0);
        for (const auto& c : song.channels)
            if (c.groovePattern == p)
            {
                CHECK (c.groovePiece >= 0 && c.groovePiece < pieceCount);
                ++rows[(std::size_t) c.groovePiece];
            }
        for (int piece = 0; piece < pieceCount; ++piece)
        {
            bool used = false;
            for (int i = 0; i < cells.steps(); ++i)
                used = used || cells.cell[(std::size_t) piece][(std::size_t) i].on();
            CHECK (rows[(std::size_t) piece] == (used ? 1 : 0));
        }
    };
    checkChannels (spec);

    // the same settings: the same pattern, notes and channels
    CHECK (regenerate (song, p, spec, set));
    CHECK ((int) song.patterns.size() == patterns && song.patterns[(std::size_t) p].name == name);
    CHECK (song.patterns[(std::size_t) p].notes == notes);
    checkChannels (spec);

    // another seed: same pattern, other notes
    auto other = spec;
    other.seed = "invierno";
    CHECK (regenerate (song, p, other, set));
    CHECK ((int) song.patterns.size() == patterns && song.patterns[(std::size_t) p].name == name);
    CHECK (song.patterns[(std::size_t) p].grooveSeed == "invierno");
    CHECK (song.patterns[(std::size_t) p].notes != notes);
    checkChannels (other);

    // the notes stay inside the pattern, and the bars reach the notes' end
    auto longer = other;
    longer.bars = 3;
    CHECK (regenerate (song, p, longer, set));
    CHECK (song.patterns[(std::size_t) p].lengthTicks == (std::int64_t) 3 * stepsPerBar * lynx::ticksPerStep);
    CHECK (! song.patterns[(std::size_t) p].notes.empty());
    for (const auto& n : song.patterns[(std::size_t) p].notes)
        CHECK (n.start >= 0 && n.start < song.patterns[(std::size_t) p].lengthTicks && n.length >= 1
               && n.start + n.length <= song.patterns[(std::size_t) p].lengthTicks);
    checkChannels (longer);

    // density and accent are the pattern's too, and a genre change rewrites the beat
    auto sparse = longer;
    sparse.density = 5;
    sparse.accent = 90;
    CHECK (regenerate (song, p, sparse, set));
    CHECK (song.patterns[(std::size_t) p].grooveDensity == 5 && song.patterns[(std::size_t) p].grooveAccent == 90);
    checkChannels (sparse);
    auto jazz = lyngroovetest::specOf ("jazz", "noche", 2, 50, 50, 0);
    CHECK (regenerate (song, p, jazz, set));
    CHECK (song.patterns[(std::size_t) p].grooveGenre == "jazz" && song.patterns[(std::size_t) p].grooveSeed == "noche");
    CHECK (song.patterns[(std::size_t) p].grooveMods == 0u && song.bpm == 138.0);
    checkChannels (jazz);

    // the settings read back after every rewrite
    const auto back = specOf (song.patterns[(std::size_t) p], set);
    CHECK (back.has_value());
    if (back)
        CHECK (back->seed == "noche" && back->density == 50 && back->accent == 50 && back->bars == 2);

    // a plain pattern is not regenerated, and its channels are left alone
    lynx::Song plain;
    plain.mixer.resize (5);
    CHECK (! regenerate (plain, 0, spec, set));
    lynx::ChannelDef def;
    plain.channels.push_back (def);
    CHECK (! regenerate (plain, 0, spec, set) && plain.channels.front().groovePattern == -1);

    // deleting the beat frees its channels (they play on as ordinary channels)
    const auto channelsBefore = (int) song.channels.size();
    int marked = 0;
    for (const auto& c : song.channels)
        marked += c.groovePattern == p ? 1 : 0;
    CHECK (marked > 0 && marked <= channelsBefore);
    song.removePattern (p);
    for (const auto& c : song.channels)
        CHECK (c.groovePattern != p);
    CHECK (plain.channels.empty() || plain.channels.front().groovePiece == -1);
}

// Round 190we: "Send to Playlist" places a clip of the beat on a free track; the pattern stays the engine's (its channels
// keep their markers and regenerating it rewrites what the clip plays).
TEST (lyngroove190we_song_send_to_playlist)
{
    using namespace lynx::lyngroove;
    const auto& set = lyngroovetest::genres();
    const auto spec = lyngroovetest::specOf ("house", "hola", 2);

    lynx::Song song;
    song.mixer.resize (5);
    const auto p = apply (song, spec, set);
    const auto length = song.patterns[(std::size_t) p].effectiveLength (song.meter());
    int grooveChannels = 0;
    for (const auto& c : song.channels)
        grooveChannels += c.groovePattern == p ? 1 : 0;

    CHECK (sendToPlaylist (song, p, 0) == 0);
    CHECK ((int) song.playlist.size() == 1);
    if (! song.playlist.empty())
    {
        CHECK (song.playlist.front().kind == lynx::ClipKind::pattern && song.playlist.front().pattern == p
               && song.playlist.front().track == 0 && song.playlist.front().start == 0 && song.playlist.front().length == length);
    }
    // unlike the Loop Starter, the beat stays editable: its settings and channel markers are kept
    CHECK (! song.patterns[(std::size_t) p].grooveGenre.empty());
    int stillGroove = 0;
    for (const auto& c : song.channels)
        stillGroove += c.groovePattern == p ? 1 : 0;
    CHECK (stillGroove == grooveChannels);

    // a second clip over the same span goes on the next free track
    CHECK (sendToPlaylist (song, p, 0) == 1);
    CHECK ((int) song.playlist.size() == 2);
    if (song.playlist.size() == 2)
        CHECK (song.playlist[1].track == 1 && song.playlist[1].start == 0 && song.playlist[1].pattern == p);

    // regenerating afterwards still writes the pattern the clips play
    auto other = spec;
    other.seed = "otra";
    CHECK (regenerate (song, p, other, set));
    CHECK (song.patterns[(std::size_t) p].grooveSeed == "otra");

    // not a LYNX Groove pattern: nothing to send
    lynx::Song plain;
    plain.mixer.resize (5);
    CHECK (sendToPlaylist (plain, 0, 0) == -1 && plain.playlist.empty());
}

// Round 190mg: the MK3 Groove Machine bridge (the controller side of the MK3 -> groove integration): the controller's
// CCs and pads are read into state and turned into the groove's commands while the groove mode is on.
TEST (lyngroove190mg_mk3_bridge)
{
    using namespace lynx::lyngroove;
    Mk3Bridge bridge;
    CHECK (! bridge.grooveMode ());
    CHECK (bridge.subMode () == GrooveSubMode::pad);
    CHECK (bridge.mode () == Mk3Mode::session);
    bridge.setGrooveMode (true);
    CHECK (bridge.grooveMode ());
    CHECK (bridge.subMode () == GrooveSubMode::pad);
    CHECK (bridge.mode () == Mk3Mode::session);
    bridge.setGrooveMode (false);
    CHECK (! bridge.grooveMode ());
    CHECK (bridge.subMode () == GrooveSubMode::pad);
}

TEST (lyngroove190mg_mk3_cc)
{
    using namespace lynx::lyngroove;
    Mk3Bridge bridge;
    bridge.setGrooveMode (true);
    // the slider is the groove master's volume
    const auto master = bridge.handleCc (Mk3Bridge::ccSlider, 127);
    CHECK (master.size() == 1);
    CHECK (master.front ().kind == Mk3Command::Kind::grooveMasterVolume);
    CHECK (master.front ().value > 0.99f);
    // play / stop
    CHECK (bridge.handleCc (Mk3Bridge::ccPlay, 127).front ().kind == Mk3Command::Kind::play);
    CHECK (bridge.handleCc (Mk3Bridge::ccStop, 127).front ().kind == Mk3Command::Kind::stopAll);
    // the pad mode switches the groove's submodes
    bridge.handleCc (Mk3Bridge::ccPadMode, 127);
    CHECK (bridge.subMode () == GrooveSubMode::pad);
    bridge.handleCc (Mk3Bridge::ccStep, 127);
    CHECK (bridge.subMode () == GrooveSubMode::step);
    bridge.handleCc (Mk3Bridge::ccKeyboard, 127);
    CHECK (bridge.subMode () == GrooveSubMode::mixer);
    bridge.handleCc (Mk3Bridge::ccChords, 127);
    CHECK (bridge.subMode () == GrooveSubMode::browser);
    // shift is the encoder's fine position
    CHECK (bridge.handleCc (Mk3Bridge::ccShift, 127).empty());
    CHECK (bridge.shiftHeld ());
}

TEST (lyngroove190mg_mk3_pad)
{
    using namespace lynx::lyngroove;
    Mk3Bridge bridge;
    bridge.setGrooveMode (true);
    bridge.handleCc (Mk3Bridge::ccPadMode, 127);
    const auto hit = bridge.handlePadNoteOn (48, 100);
    CHECK (hit.size() == 1);
    CHECK (hit.front ().kind == Mk3Command::Kind::livePadOn);
    CHECK (hit.front ().pad == 0);
    CHECK (hit.front ().vel == 100);
    // a pad that is not one of the MK3's sixteen leaves the groove alone
    CHECK (bridge.handlePadNoteOn (60, 100).empty());
    // a release of a live groove hit answers in groove pad mode
    const auto release = bridge.handlePadNoteOff (48);
    CHECK (release.size() == 1);
    CHECK (release.front ().kind == Mk3Command::Kind::livePadOff);
}

TEST (lyngroove190mg_mk3_drum_cell_param)
{
    using namespace lynx::lyngroove;
    Mk3Bridge bridge;
    bridge.setGrooveMode (true);
    bridge.handleCc (Mk3Bridge::ccPadMode, 127);
    CHECK (bridge.handleCc (Mk3Bridge::ccVolume, 127).empty()); // no command: the volume button turns the mode on
    CHECK (bridge.drumCellParamActive);
    CHECK (bridge.handlePadNoteOn (48, 100).empty()); // OFF -> GAIN: the state moves, the command waits for the encoder
    CHECK (bridge.drumCellParamState[0] == 1);
    bridge.handlePadNoteOn (48, 100);
    CHECK (bridge.drumCellParamState[0] == 2);
    bridge.handlePadNoteOn (48, 100);
    CHECK (bridge.drumCellParamState[0] == 3);
    const auto mute = bridge.handlePadNoteOn (48, 100);
    CHECK (mute.size() == 1);
    CHECK (mute.front ().kind == Mk3Command::Kind::mute);
}
