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

const GenreSet& builtinGenres()
{
    static const auto set = GenreSet::builtin();
    return set;
}

Spec clamped (Spec settings)
{
    settings.bars = std::clamp (settings.bars, 1, maxBars);
    settings.density = std::clamp (settings.density, 0, 100);
    settings.accent = std::clamp (settings.accent, 0, 100);
    settings.mods &= allModifiers;
    return settings;
}

// What one spec plays: the cells, the performance at LYNX's PPQ and which of the 25 pieces it uses.
struct Beat
{
    Pattern cells;
    std::vector<Hit> performance;
    std::array<bool, pieceCount> used {};
};

Beat beatOf (const Spec& settings, const GenreSet& genres)
{
    Beat beat;
    beat.cells = generate (settings, genres);
    beat.performance = hits (beat.cells, settings, genres, ppq);
    for (int piece = 0; piece < pieceCount; ++piece)
        for (int i = 0; i < beat.cells.steps(); ++i)
            if (beat.cells.cell[(std::size_t) piece][(std::size_t) i].on())
            {
                beat.used[(std::size_t) piece] = true;
                break;
            }
    return beat;
}

// Which channel plays each piece of `patternIndex`, -1 for none (the first row of a piece wins).
std::array<int, pieceCount> channelsOf (const Song& song, int patternIndex)
{
    std::array<int, pieceCount> out {};
    out.fill (-1);
    for (int ch = 0; ch < (int) song.channels.size(); ++ch)
    {
        const auto& c = song.channels[(std::size_t) ch];
        if (c.groovePattern == patternIndex && c.groovePiece >= 0 && c.groovePiece < pieceCount && out[(std::size_t) c.groovePiece] < 0)
            out[(std::size_t) c.groovePiece] = ch;
    }
    return out;
}

// Writes `beat` into `song.patterns[patternIndex]` and keeps the pattern's channels in step: a piece the beat no longer
// plays loses its channel (the channel exists only for this beat), a new piece gets one, and every other channel stays
// where it is with its sample and mixer settings. The seed's sample draws run in the same order as a fresh apply(), so a
// kit does not reshuffle under a density or accent change.
void write (Song& song, int patternIndex, const Genre& genre, const Spec& settings, const Beat& beat, const ApplyOptions& options)
{
    auto& target = song.patterns[(std::size_t) patternIndex];
    target.grooveGenre = genre.id;
    target.grooveSeed = settings.seed;
    target.grooveMods = settings.mods;
    target.grooveDensity = settings.density;
    target.grooveAccent = settings.accent;
    target.lengthTicks = (std::int64_t) beat.cells.bars * stepsPerBar * ticksPerStep;

    // the channels of pieces that left (or a duplicate row of one the first row already plays)
    {
        std::array<bool, pieceCount> kept {};
        std::vector<int> drop;
        for (int ch = 0; ch < (int) song.channels.size(); ++ch)
        {
            const auto& c = song.channels[(std::size_t) ch];
            if (c.groovePattern != patternIndex)
                continue;
            if (c.groovePiece < 0 || c.groovePiece >= pieceCount || ! beat.used[(std::size_t) c.groovePiece]
                || kept[(std::size_t) c.groovePiece])
                drop.push_back (ch);
            else
                kept[(std::size_t) c.groovePiece] = true;
        }
        for (auto it = drop.rbegin(); it != drop.rend(); ++it)
            song.removeChannel (*it); // (shifts the channels after it, every pattern's notes included)
    }

    auto channelOf = channelsOf (song, patternIndex);
    const auto insert = grooveInsert (song);
    loopstarter::FlRand rng ((std::uint64_t) seedFromText (settings.seed) * 2654435761ull + 0x9E3779B9ull);
    std::vector<std::string> recent;
    for (int piece = 0; piece < pieceCount; ++piece)
    {
        if (! beat.used[(std::size_t) piece])
            continue;
        const auto category = kitCategory (piece);
        std::string sample;
        if (options.library != nullptr && ! options.library->empty())
            sample = loopstarter::pickSample (*options.library, category, rng, recent);
        if (channelOf[(std::size_t) piece] >= 0) // (it already plays this piece: its own sample stays)
        {
            if (! sample.empty())
                recent.push_back (sample); // (the draw stays in the stream a fresh apply() would use)
            continue;
        }

        ChannelDef def;
        def.name = pieceInfo (piece).name;
        def.mixerTrack = insert;
        def.groovePattern = patternIndex;
        def.groovePiece = piece;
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

    target.notes.clear();
    for (const auto& h : beat.performance)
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
    const auto settings = clamped (spec);
    const auto& genre = genres.at (settings.genre);
    const auto beat = beatOf (settings, genres);

    lynx::Pattern pattern;
    pattern.name = options.patternName.empty() ? nextPatternName (song) : options.patternName;
    song.patterns.push_back (std::move (pattern));
    const auto patternIndex = (int) song.patterns.size() - 1;
    write (song, patternIndex, genre, settings, beat, options);

    if (options.setTempo)
        song.bpm = (double) genre.bpm;
    song.currentPattern = patternIndex;
    return patternIndex;
}

int apply (Song& song, const Spec& spec, const ApplyOptions& options)
{
    return apply (song, spec, builtinGenres(), options);
}

bool regenerate (Song& song, int pattern, const Spec& spec, const GenreSet& genres, const ApplyOptions& options)
{
    if (pattern < 0 || pattern >= (int) song.patterns.size() || song.patterns[(std::size_t) pattern].grooveGenre.empty())
        return false;
    const auto settings = clamped (spec);
    const auto& genre = genres.at (settings.genre);
    if (genre.id.empty()) // (an empty set cannot describe a beat)
        return false;
    const auto beat = beatOf (settings, genres);
    write (song, pattern, genre, settings, beat, options);
    if (options.setTempo)
        song.bpm = (double) genre.bpm;
    return true;
}

bool regenerate (Song& song, int pattern, const Spec& spec, const ApplyOptions& options)
{
    return regenerate (song, pattern, spec, builtinGenres(), options);
}

int sendToPlaylist (Song& song, int pattern, std::int64_t at)
{
    if (pattern < 0 || pattern >= (int) song.patterns.size() || song.patterns[(std::size_t) pattern].grooveGenre.empty())
        return -1;
    const auto length = std::max<std::int64_t> (ticksPerStep, song.patterns[(std::size_t) pattern].effectiveLength (song.meter()));
    at = std::max<std::int64_t> (0, at);
    // FL's "There aren't enough empty playlist tracks available.": the first track free over the clip's span
    constexpr int maxTracks = 500;
    int track = -1;
    for (int t = 0; t < maxTracks && track < 0; ++t)
    {
        const bool used = std::any_of (song.playlist.begin(), song.playlist.end(), [&] (const Clip& c) {
            return c.track == t && c.start < at + length && c.start + c.length > at;
        });
        if (! used)
            track = t;
    }
    if (track < 0)
        return -1;
    Clip clip;
    clip.pattern = pattern;
    clip.track = track;
    clip.start = at;
    clip.length = length;
    song.playlist.push_back (clip);
    song.currentPattern = pattern;
    return track;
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
