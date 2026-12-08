#include "core/LynxGrooveSong.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace lynx::lyngroove
{
namespace
{
// A shared insert for every LYNX Groove channel, as the Loop Starter's "LS Steps" (reused once it exists).
int grooveInsert (Song& song)
{
    for (std::size_t i = 1; i < song.mixer.size(); ++i)
        if (song.mixer[i].name == "LYNX Groove")
            return (int) i;
    const auto insert = song.claimFreeInsert();
    if (insert > 0)
        song.mixer[(std::size_t) insert].name = "LYNX Groove";
    return insert;
}

bool uses (const Pattern& cells, int piece) noexcept
{
    for (int i = 0; i < cells.steps(); ++i)
        if (cells.cell[(std::size_t) piece][(std::size_t) i].on())
            return true;
    return false;
}

const GenreSet& builtinGenres()
{
    static const auto set = GenreSet::builtin();
    return set;
}
} // namespace

const char* kitCategory (int piece) noexcept
{
    // The one-shot categories LoopStarter's classifier knows, so a local library can supply every piece; without
    // samples, builtinDrumFor maps them onto the four built-in drums.
    switch (piece)
    {
        case kick:
        case kickSoft: return "kick";
        case snare:
        case snareSoft: return "snare";
        case closedHat:
        case closedHatSoft: return "closed hat";
        case openHat:
        case openHatSoft: return "open hat";
        case egg: return "shaker";
        case clap: return "clap";
        case rim: return "rim";
        case ride: return "ride";
        case shaker: return "shaker";
        case tomLow:
        case tomMid:
        case tomHigh: return "tom";
        case crash: return "crash";
        case cowbell: return "cowbell";
        case congaHigh:
        case congaLow:
        case timbalHigh:
        case timbalLow: return "hand drums";
        case clave:
        case guiro: return "percussion";
        case tambourine: return "shaker";
        case pieceCount: break;
    }
    return "percussion";
}

std::string nextPatternName (const Song& song)
{
    for (int n = 1;; ++n)
    {
        const auto name = "LYNX Groove #" + std::to_string (n);
        if (std::none_of (song.patterns.begin(), song.patterns.end(), [&] (const lynx::Pattern& p) { return p.name == name; }))
            return name;
    }
}

int apply (Song& song, const Spec& spec, const GenreSet& genres, const ApplyOptions& options)
{
    Spec settings = spec;
    settings.bars = std::clamp (settings.bars, 1, maxBars);
    settings.density = std::clamp (settings.density, 0, 100);
    settings.accent = std::clamp (settings.accent, 0, 100);
    settings.mods &= allModifiers;

    const auto& genre = genres.at (settings.genre);
    const auto cells = generate (settings, genres);
    const auto performance = hits (cells, settings, genres, ppq);

    lynx::Pattern pattern;
    pattern.name = options.patternName.empty() ? nextPatternName (song) : options.patternName;
    pattern.grooveGenre = genre.id;
    pattern.grooveSeed = settings.seed;
    pattern.grooveMods = settings.mods;
    pattern.grooveDensity = settings.density;
    pattern.grooveAccent = settings.accent;
    pattern.lengthTicks = (std::int64_t) cells.bars * stepsPerBar * ticksPerStep;
    song.patterns.push_back (std::move (pattern));
    const auto patternIndex = (int) song.patterns.size() - 1;
    auto& target = song.patterns[(std::size_t) patternIndex];

    const auto insert = grooveInsert (song);
    // Same settings and library, same kit: the draws come from the beat's own seed.
    loopstarter::FlRand rng ((std::uint64_t) seedFromText (settings.seed) * 2654435761ull + 0x9E3779B9ull);
    std::vector<std::string> recent;
    std::array<int, pieceCount> channelOf {};
    channelOf.fill (-1);

    for (int piece = 0; piece < pieceCount; ++piece)
    {
        if (! uses (cells, piece))
            continue;

        ChannelDef def;
        def.name = pieceInfo (piece).name;
        def.mixerTrack = insert;
        const auto category = kitCategory (piece);
        std::string sample;
        if (options.library != nullptr && ! options.library->empty())
            sample = loopstarter::pickSample (*options.library, category, rng, recent);
        if (! sample.empty())
        {
            def.instrument = InstrumentKind::sampler;
            def.samplePath = sample;
            recent.push_back (sample);
        }
        else
            def.instrument = loopstarter::builtinDrumFor (category);
        song.channels.push_back (std::move (def));
        channelOf[(std::size_t) piece] = (int) song.channels.size() - 1;
    }

    for (const auto& h : performance)
    {
        const auto channel = channelOf[(std::size_t) h.piece];
        if (channel < 0)
            continue;
        Note note;
        note.start = h.tick;
        note.length = std::max<std::int64_t> (1, std::min<std::int64_t> (h.duration, target.lengthTicks - h.tick));
        note.channel = channel;
        note.key = 60; // the built-in drums and a sampler at its root, as the Loop Starter writes them
        note.velocity = (float) h.velocity / 127.0f;
        target.notes.push_back (note);
    }
    target.sortNotes();

    if (options.setTempo)
        song.bpm = (double) genre.bpm;
    song.currentPattern = patternIndex;
    return patternIndex;
}

int apply (Song& song, const Spec& spec, const ApplyOptions& options)
{
    return apply (song, spec, builtinGenres(), options);
}

std::optional<Spec> specOf (const lynx::Pattern& pattern, const GenreSet& genres)
{
    if (pattern.grooveGenre.empty())
        return std::nullopt;
    const auto index = genres.indexOf (pattern.grooveGenre);
    if (index < 0)
        return std::nullopt;

    Spec spec;
    spec.genre = index;
    spec.seed = pattern.grooveSeed;
    spec.mods = pattern.grooveMods & allModifiers;
    spec.density = std::clamp (pattern.grooveDensity, 0, 100);
    spec.accent = std::clamp (pattern.grooveAccent, 0, 100);
    const auto loop = (std::int64_t) stepsPerBar * ticksPerStep;
    const auto bars = pattern.lengthTicks > 0 ? (int) ((pattern.lengthTicks + loop - 1) / loop) : 2;
    spec.bars = std::clamp (bars, 1, maxBars);
    return spec;
}

std::optional<Spec> specOf (const lynx::Pattern& pattern)
{
    return specOf (pattern, builtinGenres());
}
} // namespace lynx::lyngroove
