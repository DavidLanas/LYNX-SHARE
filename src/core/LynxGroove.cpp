#include "core/LynxGroove.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace lynx::lyngroove
{
// The pieces, their kit notes and durations: CAJA's pieces.rs, index for index (the order is part of the data).
namespace
{
constexpr PieceInfo pieces[pieceCount] = {
    { "kick", "Kick", 36, 80, Group::kick, false },
    { "snare", "Snare", 37, 60, Group::snare, false },
    { "ch", "Closed hat", 38, 24, Group::hat, false },
    { "oh", "Open hat", 39, 180, Group::hat, false },
    { "kick2", "Kick 2", 40, 100, Group::kick, false },
    { "sn2", "Snare 2", 41, 50, Group::snare, false },
    { "ch2", "Closed hat 2", 42, 20, Group::hat, false },
    { "oh2", "Open hat 2", 43, 200, Group::hat, false },
    { "egg", "Egg", 48, 18, Group::perc, false },
    { "clap", "Clap", 45, 48, Group::snare, false },
    { "rim", "Rim", 46, 28, Group::snare, false },
    { "ride", "Ride", 47, 110, Group::cymbal, false },
    { "shaker", "Shaker", 44, 22, Group::perc, false },
    { "tom1", "Tom 1", 49, 100, Group::tom, false },
    { "tom2", "Tom 2", 50, 90, Group::tom, false },
    { "tom3", "Tom 3", 51, 80, Group::tom, false },
    { "crash", "Crash", 52, 360, Group::cymbal, true },
    { "cowbell", "Cowbell", 53, 70, Group::perc, true },
    { "congaH", "High conga", 54, 70, Group::perc, true },
    { "congaL", "Low conga", 55, 90, Group::perc, true },
    { "clave", "Clave", 56, 40, Group::perc, true },
    { "timbalH", "High timbal", 57, 70, Group::perc, true },
    { "timbalL", "Low timbal", 58, 90, Group::perc, true },
    { "guiro", "Güiro", 59, 40, Group::perc, true },
    { "pandereta", "Tambourine", 60, 60, Group::perc, true },
};

constexpr const char* accentIds[] = { "standard", "offbeat", "backbeat", "sync" };

constexpr std::array<int, stepsPerBar> accentStandard { 6, 0, 0, 0, 6, 0, 0, 0, 6, 0, 0, 0, 6, 0, 0, 0 };
constexpr std::array<int, stepsPerBar> accentOffbeat { 4, 0, 8, 0, 4, 0, 8, 0, 4, 0, 8, 0, 4, 0, 8, 0 };
constexpr std::array<int, stepsPerBar> accentBackbeat { 8, 0, 0, 0, 10, 0, 0, 0, 6, 0, 0, 0, 10, 0, 0, 0 };
constexpr std::array<int, stepsPerBar> accentSync { 6, 0, 0, 6, 4, 0, 6, 0, 6, 0, 0, 6, 4, 0, 6, 0 };
constexpr std::array<int, stepsPerBar> accentNone {};

// CAJA's mulberry32 (core/src/rng.rs): the generator of the original web app, same order of consumption.
struct Mulberry32
{
    std::uint32_t state;
    explicit Mulberry32 (std::uint32_t seed) noexcept : state (seed) {}
    double next() noexcept
    {
        state += 0x6D2B79F5u;
        auto x = state;
        x = (x ^ (x >> 15)) * (x | 1u);
        x ^= x + (x ^ (x >> 7)) * (x | 61u);
        return (double) (x ^ (x >> 14)) / 4294967296.0;
    }
};

// JavaScript's Math.round, as CAJA's js_round: .5 goes up.
int jsRound (double x) noexcept
{
    return (int) std::floor (x + 0.5);
}

Group groupOf (int piece) noexcept
{
    return piece >= 0 && piece < pieceCount ? pieces[piece].group : Group::perc;
}

// CAJA's adjust(): the mods' and the density's effect on one piece's probability at one step.
double adjust (double p0, int piece, int step, int bar, const Spec& spec, double jitter) noexcept
{
    double p = p0;
    const auto m = spec.mods;
    if (bar > 0 && p > 16.0 && p < 90.0)
        p += (jitter - 0.5) * 12.0;

    if ((m & modSyncopado) != 0 && groupOf (piece) == Group::kick)
    {
        if (step == 3 || step == 6 || step == 10 || step == 13 || step == 14)
            p += 38.0;
        if (step == 4 || step == 12)
            p *= 0.35;
    }
    if ((m & modSyncopado) != 0 && piece == snare && (step == 3 || step == 6 || step == 10 || step == 14))
        p += 22.0;

    if ((m & modVerso) != 0)
    {
        p *= 0.84;
        if (piece == openHat || piece == openHatSoft || piece == clap || piece == crash)
            p *= 0.35;
    }
    if ((m & modCoro) != 0)
    {
        p *= 1.06;
        if (piece == clap && (step == 4 || step == 12))
            p = std::max (p, 94.0);
        if ((piece == openHat || piece == openHatSoft) && step % 4 == 2)
            p = std::max (p, 48.0);
        if (piece == crash && step == 0 && bar % 2 == 0)
            p = 100.0;
    }
    if ((m & modSixteenths) != 0 && (piece == closedHat || piece == closedHatSoft) && step % 2 == 1)
        p = std::max (p, 60.0);
    if ((m & modEighths) != 0 && (piece == closedHat || piece == closedHatSoft || piece == shaker) && step % 2 == 1)
        p = 0.0;

    if (piece == crash)
    {
        if (step != 0)
            p = 0.0;
        else if (bar > 0 && (m & modCoro) == 0)
            p = 0.0;
    }

    const double factor = 1.0 + ((double) (spec.density - 50) / 50.0) * 0.75;
    if (! (p >= 97.0 && factor < 1.0 && spec.density >= 18))
        p *= factor;
    return std::clamp (p, 0.0, 100.0);
}

bool canGhost (int piece) noexcept
{
    return piece == snare || piece == snareSoft || piece == closedHat || piece == closedHatSoft || piece == rim;
}

// CAJA's decide(): three draws -> the cell of one piece at one step (empty when the draw misses).
std::optional<Cell> decide (const Genre& genre, int piece, int step, int bar, const Spec& spec, double jitter, double draw,
                            double vrand, double accScale) noexcept
{
    const auto* def = genre.piece (piece);
    if (def == nullptr)
        return std::nullopt;

    const auto& acc = accentProfile (genre.accent);
    const double p = adjust ((double) def->probability[(std::size_t) step], piece, step, bar, spec, jitter);

    if (draw * 100.0 < p)
    {
        bool ghost = false;
        double velocity = 0.0;
        if (p < 40.0 && canGhost (piece))
        {
            ghost = true;
            velocity = 22.0 + jsRound (p * 0.45 + vrand * 8.0);
        }
        else if (p < 55.0 && groupOf (piece) == Group::kick)
        {
            velocity = jsRound ((double) def->velocity * 0.66 + (vrand - 0.5) * 6.0);
        }
        else if (p < 75.0)
        {
            velocity = jsRound ((double) def->velocity * 0.84 + (vrand - 0.5) * 6.0);
        }
        else
        {
            velocity = (double) def->velocity + (double) acc[(std::size_t) step] * accScale + jsRound ((vrand - 0.5) * 8.0);
        }

        if ((spec.mods & modGhost) != 0 && canGhost (piece) && p < 72.0 && p >= 40.0)
        {
            ghost = true;
            velocity = std::min (velocity, (double) (36 + jsRound (vrand * 16.0)));
        }

        const int lo = ghost ? 12 : 24, hi = ghost ? 64 : 127;
        return Cell { (std::uint8_t) std::clamp (jsRound (velocity), lo, hi), ghost };
    }

    if ((spec.mods & modGhost) != 0 && canGhost (piece) && step % 2 == 1 && draw > 0.8)
        return Cell { (std::uint8_t) (18 + jsRound (vrand * 20.0)), true };
    return std::nullopt;
}

void applyHalfTime (Pattern& pat) noexcept
{
    for (int i = 0; i < pat.steps(); ++i)
    {
        const int s = i % stepsPerBar;
        if (s == 4 || s == 12)
        {
            for (const int id : { snare, snareSoft, clap })
            {
                auto& c = pat.cell[(std::size_t) id][(std::size_t) i];
                if (c.on() && ! c.ghost)
                    c = Cell {};
            }
        }
        if (s == 8)
        {
            auto& sn = pat.cell[(std::size_t) snare][(std::size_t) i];
            const auto previous = sn.on() && ! sn.ghost ? sn.velocity : (std::uint8_t) 0;
            sn.velocity = std::max<std::uint8_t> (previous, 116);
            sn.ghost = false;
        }
    }
}

void applyFill (Pattern& pat) noexcept
{
    const int base = (pat.bars - 1) * stepsPerBar;
    pat.cell[(std::size_t) crash][(std::size_t) base] = Cell { 122, false };
    constexpr int seq[8][3] = { { tomLow, 8, 106 }, { tomLow, 9, 110 }, { tomMid, 10, 112 }, { tomMid, 11, 116 },
                                { tomMid, 12, 118 }, { tomHigh, 13, 120 }, { tomHigh, 14, 122 }, { tomHigh, 15, 126 } };
    for (const auto& hit : seq)
        pat.cell[(std::size_t) hit[0]][(std::size_t) (base + hit[1])] = Cell { (std::uint8_t) hit[2], false };

    for (int s = 8; s < 14; ++s)
    {
        pat.cell[(std::size_t) closedHat][(std::size_t) (base + s)] = Cell {};
        pat.cell[(std::size_t) openHat][(std::size_t) (base + s)] = Cell {};
        auto& sn = pat.cell[(std::size_t) snare][(std::size_t) (base + s)];
        if (sn.on() && ! sn.ghost)
            sn = Cell {};
    }
    pat.cell[(std::size_t) snare][(std::size_t) (base + 14)] = Cell { 104, false };
    pat.cell[(std::size_t) snare][(std::size_t) (base + 15)] = Cell { 124, false };
}

void applyChoke (Pattern& pat) noexcept
{
    for (int i = 0; i < pat.steps(); ++i)
        if (pat.cell[(std::size_t) openHat][(std::size_t) i].on() || pat.cell[(std::size_t) openHatSoft][(std::size_t) i].on())
        {
            pat.cell[(std::size_t) closedHat][(std::size_t) i] = Cell {};
            pat.cell[(std::size_t) closedHatSoft][(std::size_t) i] = Cell {};
        }
}

// CAJA's timing.rs displacement(): swing, triplet push and the deterministic humanisation of one hit.
std::pair<int, int> displacement (int step, const char* pieceId, int swing, int human, std::string_view seed, bool tripletPush,
                                  std::uint32_t mods) noexcept
{
    int ticks = 0;
    if (step % 2 == 1)
        ticks += jsRound ((double) swing / 100.0 * 48.0);
    if (((mods & modShuffle) != 0 || tripletPush) && step % 4 == 2)
        ticks += jsRound ((double) swing / 100.0 * 90.0);

    int velocity = 0;
    if (human > 0)
    {
        std::string key (seed);
        key += ':';
        key += pieceId;
        key += ':';
        key += std::to_string (step);
        Mulberry32 r (seedFromText (key) ^ 0x9E3779B9u);
        ticks += jsRound ((r.next() - 0.5) * 2.0 * ((double) human / 100.0) * 18.0);
        velocity = jsRound ((r.next() - 0.5) * 2.0 * ((double) human / 100.0) * 16.0);
    }
    return { ticks, velocity };
}

std::vector<std::string_view> split (std::string_view text, char separator)
{
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (start <= text.size())
    {
        const auto at = text.find (separator, start);
        const auto end = at == std::string_view::npos ? text.size() : at;
        out.push_back (text.substr (start, end - start));
        if (at == std::string_view::npos)
            break;
        start = at + 1;
    }
    return out;
}

std::string_view trimmed (std::string_view s) noexcept
{
    while (! s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r'))
        s.remove_prefix (1);
    while (! s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.remove_suffix (1);
    return s;
}

template <typename T>
bool parseInt (std::string_view text, T& value)
{
    const auto s = trimmed (text);
    if (s.empty())
        return false;
    auto at = s.data();
    const auto end = s.data() + s.size();
    const auto result = std::from_chars (at, end, value);
    return result.ec == std::errc() && result.ptr == end;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
const PieceInfo& pieceInfo (int piece) noexcept
{
    return pieces[(std::size_t) std::clamp (piece, 0, pieceCount - 1)];
}

int pieceIndex (std::string_view id) noexcept
{
    for (int i = 0; i < pieceCount; ++i)
        if (id == pieces[(std::size_t) i].id)
            return i;
    return -1;
}

const std::array<int, pieceCount>& defaultNotes() noexcept
{
    static const auto notes = [] {
        std::array<int, pieceCount> out {};
        for (int i = 0; i < pieceCount; ++i)
            out[(std::size_t) i] = pieces[(std::size_t) i].note;
        return out;
    }();
    return notes;
}

std::optional<Accent> accentFromId (std::string_view id) noexcept
{
    for (int i = 0; i < 4; ++i)
        if (id == accentIds[i])
            return (Accent) i;
    return std::nullopt;
}

const char* accentId (Accent accent) noexcept
{
    const auto i = (int) accent;
    return i >= 0 && i < 4 ? accentIds[i] : accentIds[0];
}

const std::array<int, stepsPerBar>& accentProfile (Accent accent) noexcept
{
    switch (accent)
    {
        case Accent::offbeat: return accentOffbeat;
        case Accent::backbeat: return accentBackbeat;
        case Accent::sync: return accentSync;
        case Accent::standard: break;
    }
    return accentStandard;
}

const char* modifierName (std::uint32_t bit) noexcept
{
    switch (bit)
    {
        case modGhost: return "ghost notes";
        case modHalfTime: return "half-time";
        case modShuffle: return "shuffle";
        case modSyncopado: return "syncopated";
        case modFill: return "fill";
        case modVerso: return "verse";
        case modCoro: return "chorus";
        case modSixteenths: return "sixteenths";
        case modEighths: return "eighths";
        default: break;
    }
    return nullptr;
}

std::string modsToText (std::uint32_t mods)
{
    std::string out;
    for (std::uint32_t bit = 1; bit <= allModifiers; bit <<= 1)
        if ((mods & bit) != 0)
            if (const auto* name = modifierName (bit))
            {
                if (! out.empty())
                    out += " · ";
                out += name;
            }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
const PieceTemplate* Genre::piece (int index) const noexcept
{
    if (index < 0 || index >= pieceCount)
        return nullptr;
    const auto& slot = pieces[(std::size_t) index];
    return slot ? &*slot : nullptr;
}

const Genre* GenreSet::find (std::string_view id) const noexcept
{
    for (const auto& g : genres)
        if (g.id == id)
            return &g;
    return nullptr;
}

int GenreSet::indexOf (std::string_view id) const noexcept
{
    for (std::size_t i = 0; i < genres.size(); ++i)
        if (genres[i].id == id)
            return (int) i;
    return -1;
}

const Genre& GenreSet::at (int index) const noexcept
{
    if (genres.empty())
    {
        static const Genre none;
        return none;
    }
    return genres[(std::size_t) std::clamp (index, 0, (int) genres.size() - 1)];
}

std::vector<std::string> GenreSet::families() const
{
    std::vector<std::string> out;
    for (const auto& g : genres)
        if (std::find (out.begin(), out.end(), g.family) == out.end())
            out.push_back (g.family);
    return out;
}

std::vector<const Genre*> GenreSet::inFamily (std::string_view family) const
{
    std::vector<const Genre*> out;
    for (const auto& g : genres)
        if (g.family == family)
            out.push_back (&g);
    return out;
}

std::vector<const Genre*> GenreSet::listed() const
{
    std::vector<const Genre*> out;
    out.reserve (genres.size());
    for (const auto& g : genres)
        out.push_back (&g);
    return out;
}

GenreSet GenreSet::builtin()
{
    auto set = fromText (builtinGenreText());
    return set ? std::move (*set) : GenreSet {};
}

std::optional<GenreSet> GenreSet::fromText (std::string_view text, std::string* error)
{
    GenreSet out;
    const auto fail = [error] (int line, const std::string& why) {
        if (error != nullptr)
            *error = "line " + std::to_string (line) + ": " + why;
        return std::nullopt;
    };

    int lineNumber = 0;
    for (const auto rawLine : split (text, '\n'))
    {
        ++lineNumber;
        const auto line = trimmed (rawLine);
        if (line.empty() || line.front() == '#')
            continue;

        const auto fields = split (line, '|');
        if (fields.size() != 9u)
            return fail (lineNumber, "expected 9 fields, found " + std::to_string (fields.size()));

        Genre genre;
        genre.family = std::string (trimmed (fields[0]));
        genre.id = std::string (trimmed (fields[1]));
        genre.name = std::string (trimmed (fields[2]));
        if (genre.id.empty() || genre.name.empty())
            return fail (lineNumber, "empty id or name");
        if (out.find (genre.id) != nullptr)
            return fail (lineNumber, "duplicate genre id \"" + genre.id + "\"");
        if (! parseInt (fields[3], genre.bpm) || genre.bpm < 20 || genre.bpm > 400)
            return fail (lineNumber, "bpm out of 20..400");
        if (! parseInt (fields[4], genre.swing) || genre.swing < 0 || genre.swing > 100)
            return fail (lineNumber, "swing out of 0..100");
        if (! parseInt (fields[5], genre.human) || genre.human < 0 || genre.human > 100)
            return fail (lineNumber, "human out of 0..100");
        const auto accent = accentFromId (trimmed (fields[6]));
        if (! accent)
            return fail (lineNumber, "unknown accent \"" + std::string (trimmed (fields[6])) + "\"");
        genre.accent = *accent;
        int triplet = 0;
        if (! parseInt (fields[7], triplet) || (triplet != 0 && triplet != 1))
            return fail (lineNumber, "triplet push must be 0 or 1");

        genre.tripletPush = triplet == 1;

        int pieceCountRead = 0;
        for (const auto rawPiece : split (fields[8], ';'))
        {
            const auto entry = trimmed (rawPiece);
            if (entry.empty())
                continue;
            const auto parts = split (entry, ':');
            if (parts.size() != 3u)
                return fail (lineNumber, "piece \"" + std::string (entry) + "\" is not id:velocity:p0,…,p15");

            const int index = pieceIndex (trimmed (parts[0]));
            if (index < 0)
                return fail (lineNumber, "unknown piece \"" + std::string (trimmed (parts[0])) + "\"");
            if (genre.pieces[(std::size_t) index])
                return fail (lineNumber, "duplicate piece \"" + std::string (trimmed (parts[0])) + "\"");

            PieceTemplate piece;
            if (! parseInt (parts[1], piece.velocity) || piece.velocity < 1 || piece.velocity > 127)
                return fail (lineNumber, "velocity out of 1..127");

            const auto numbers = split (parts[2], ',');
            if (numbers.size() != (std::size_t) stepsPerBar)
                return fail (lineNumber, "expected " + std::to_string (stepsPerBar) + " probabilities, found "
                                             + std::to_string (numbers.size()));
            for (std::size_t i = 0; i < numbers.size(); ++i)
            {
                int value = 0;
                if (! parseInt (numbers[i], value) || value < 0 || value > 100)
                    return fail (lineNumber, "probability out of 0..100");
                piece.probability[i] = (std::uint8_t) value;
            }
            genre.pieces[(std::size_t) index] = piece;
            ++pieceCountRead;
        }
        if (pieceCountRead == 0)
            return fail (lineNumber, "a genre needs at least one piece");

        out.genres.push_back (std::move (genre));
    }

    if (out.genres.empty())
        return fail (lineNumber, "no genres");
    if (error != nullptr)
        error->clear();
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
int Pattern::countOn() const noexcept
{
    int n = 0;
    for (int p = 0; p < pieceCount; ++p)
        for (int i = 0; i < steps(); ++i)
            if (cell[(std::size_t) p][(std::size_t) i].on())
                ++n;
    return n;
}

int Pattern::signedVelocity (int piece, int index) const noexcept
{
    if (piece < 0 || piece >= pieceCount || index < 0 || index >= steps())
        return 0;
    const auto& c = cell[(std::size_t) piece][(std::size_t) index];
    return c.on() ? (c.ghost ? -(int) c.velocity : (int) c.velocity) : 0;
}

void Pattern::clear() noexcept
{
    for (auto& row : cell)
        row.fill (Cell {});
}

Pattern generate (const Spec& spec, const GenreSet& genres)
{
    Pattern pattern;
    pattern.bars = std::clamp (spec.bars, 1, maxBars);
    const auto& genre = genres.at (spec.genre);

    const auto seed = seedFromText (spec.seed);
    Mulberry32 rnd (seed);
    // The five pieces added after CAJA's first 20 draw from their own stream: the original genres keep their patterns.
    Mulberry32 rndExtra (seed ^ 0x5BD1E995u);
    const double accentScale = (double) spec.accent / 50.0;

    for (int bar = 0; bar < pattern.bars; ++bar)
    {
        for (int piece = 0; piece < 20; ++piece)
            for (int step = 0; step < stepsPerBar; ++step)
            {
                const double jitter = rnd.next(), draw = rnd.next(), vrand = rnd.next();
                if (const auto c = decide (genre, piece, step, bar, spec, jitter, draw, vrand, accentScale))
                    pattern.cell[(std::size_t) piece][(std::size_t) (bar * stepsPerBar + step)] = *c;
            }
        for (int piece = 20; piece < pieceCount; ++piece)
            for (int step = 0; step < stepsPerBar; ++step)
            {
                const double jitter = rndExtra.next(), draw = rndExtra.next(), vrand = rndExtra.next();
                if (const auto c = decide (genre, piece, step, bar, spec, jitter, draw, vrand, accentScale))
                    pattern.cell[(std::size_t) piece][(std::size_t) (bar * stepsPerBar + step)] = *c;
            }
    }

    if ((spec.mods & modHalfTime) != 0)
        applyHalfTime (pattern);
    if ((spec.mods & modFill) != 0)
        applyFill (pattern);
    applyChoke (pattern);
    return pattern;
}

std::vector<Hit> hits (const Pattern& pattern, const Spec& spec, const GenreSet& genres, int targetPpq)
{
    const auto& genre = genres.at (spec.genre);
    const int steps = pattern.steps();
    const int loopTicks = steps * sourceTicksPerStep;

    std::vector<Hit> out;
    out.reserve ((std::size_t) pattern.countOn());

    for (int piece = 0; piece < pieceCount; ++piece)
        for (int step = 0; step < steps; ++step)
        {
            const auto& c = pattern.cell[(std::size_t) piece][(std::size_t) step];
            if (! c.on())
                continue;
            const auto [dt, dv] = displacement (step, pieces[(std::size_t) piece].id, genre.swing, genre.human, spec.seed,
                                                genre.tripletPush, spec.mods);
            Hit h;
            h.tick = std::clamp (step * sourceTicksPerStep + dt, 0, loopTicks - 1);
            h.duration = pieces[(std::size_t) piece].duration;
            h.piece = piece;
            h.note = pieces[(std::size_t) piece].note;
            h.velocity = std::clamp ((int) c.velocity + dv, 1, 127);
            h.ghost = c.ghost;
            out.push_back (h);
        }

    std::stable_sort (out.begin(), out.end(), [] (const Hit& a, const Hit& b) {
        return a.tick != b.tick ? a.tick < b.tick : a.note < b.note;
    });

    // A note that comes back before its duration ends is cut short (CAJA's build_hits).
    int next[128];
    std::fill (next, next + 128, -1);
    for (auto it = out.rbegin(); it != out.rend(); ++it)
    {
        auto& h = *it;
        const int nextTick = next[h.note & 127];
        if (nextTick >= 0 && h.tick + h.duration >= nextTick)
            h.duration = std::max (nextTick - h.tick - 8, 12);
        next[h.note & 127] = h.tick;
    }

    if (targetPpq > 0 && targetPpq != sourcePpq)
    {
        const double scale = (double) targetPpq / (double) sourcePpq;
        for (auto& h : out)
        {
            h.tick = (int) std::llround ((double) h.tick * scale);
            h.duration = std::max (1, (int) std::llround ((double) h.duration * scale));
        }
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------------
std::uint32_t seedFromText (std::string_view text) noexcept
{
    const bool digits = ! text.empty() && std::all_of (text.begin(), text.end(), [] (char c) { return c >= '0' && c <= '9'; });
    if (digits && text.size() < 10)
    {
        std::uint64_t value = 0;
        for (const auto c : text)
            value = value * 10 + (std::uint64_t) (c - '0');
        return (std::uint32_t) value;
    }
    std::uint32_t hash = 2166136261u;
    for (const auto c : text)
    {
        hash ^= (std::uint32_t) (unsigned char) c;
        hash *= 16777619u;
    }
    return hash;
}

std::uint32_t randomSeed() noexcept
{
    static std::atomic<std::uint64_t> counter { 0x9E3779B97F4A7C15ull };
    const auto now = (std::uint64_t) std::chrono::system_clock::now().time_since_epoch().count();
    std::uint64_t z = now ^ counter.fetch_add (0x9E3779B97F4A7C15ull, std::memory_order_relaxed);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return (std::uint32_t) (100000ull + z % 999900000ull);
}
} // namespace lynx::lyngroove
