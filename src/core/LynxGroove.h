#pragma once

// "LYNX Groove", the seed-driven drum-pattern engine of LYNX's own (round 190wc), beside the FL-exact Loop Starter
// (core/LoopStarter.h): pick a genre and get a pattern decided step by step from per-piece probabilities, with density,
// an accent profile, nine groove modifiers and a seed that can be typed as text. Everything a pattern is comes from the
// seed, so the same seed gives the same pattern and the same performance on every computer.
//
// Ported from CAJA Groove Maschine's engine (core/src/pattern.rs, timing.rs, rng.rs and core/data/genres.json,
// GPL-3.0-or-later; LYNX is AGPL-3.0-or-later): the 53 genres, their probability tables and every arithmetic step are
// kept identical, and tests/LynxGrooveTests.inc holds golden hashes taken from CAJA's own engine. Two deliberate
// differences: the pieces keep CAJA's order and identifiers, so the humanise hash matches, and the genre data is
// embedded here (core/LynxGrooveGenres.cpp) instead of read from a file.
//
// Additive: no line of core/LoopStarter.* changes, so a project that uses FL's Loop Starter plays exactly as before.
// The bridge to a Song (kit channels, Note ticks) is a later round; docs/analise/REA_rodada190wc-lyngroove.md has the
// plan and the mapping of the 25 pieces to LYNX's drum categories. No JUCE, no files, no allocation in the pattern
// engine itself.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lynx::lyngroove
{
constexpr int stepsPerBar = 16;
constexpr int maxBars = 8;
constexpr int maxSteps = stepsPerBar * maxBars;
constexpr int sourcePpq = 480; // the engine's own PPQ (CAJA's); hits() scales to the caller's
constexpr int sourceTicksPerStep = sourcePpq / 4;

// The 25 pieces, in CAJA's order: the index enters the probability tables and the humanise hash, so it must not move.
enum Piece : int
{
    kick = 0, snare, closedHat, openHat, kickSoft, snareSoft, closedHatSoft, openHatSoft, egg, clap, rim, ride, shaker,
    tomLow, tomMid, tomHigh, crash, cowbell, congaHigh, congaLow, clave, timbalHigh, timbalLow, guiro, tambourine,
    pieceCount
};

enum class Group : std::uint8_t { kick, snare, hat, cymbal, perc, tom };

struct PieceInfo
{
    const char* id;    // CAJA's stable id ("ch", "kick2"…), used by the humanise hash
    const char* name;  // display name
    int note = 36;     // the kit's MIDI note (C1 upwards, the 25 pads of CAJA's drum machine)
    int duration = sourceTicksPerStep;
    Group group = Group::perc;
    bool extra = false; // beyond the 16 pads of the base kit
};

const PieceInfo& pieceInfo (int piece) noexcept;
int pieceIndex (std::string_view id) noexcept; // -1 when there is no such piece
const std::array<int, pieceCount>& defaultNotes() noexcept; // the 25 kit notes

// --- the accent profile (the velocity lift of the "safe" hits, one value per step) -----------------------------------
enum class Accent : std::uint8_t { standard, offbeat, backbeat, sync };
std::optional<Accent> accentFromId (std::string_view id) noexcept;
const char* accentId (Accent accent) noexcept;
const std::array<int, stepsPerBar>& accentProfile (Accent accent) noexcept;

// --- the groove modifiers (CAJA's MOD_* bits, same order) -----------------------------------------------------------
enum Modifier : std::uint32_t
{
    modGhost = 1u << 0,       // ghost notes: quiet hits where the probability is low
    modHalfTime = 1u << 1,    // the backbeat on 3 only, a heavy snare on 3
    modShuffle = 1u << 2,     // the offbeat eighth pushed towards the triplet
    modSyncopado = 1u << 3,   // kick before 2 and 4, snare off the grid
    modFill = 1u << 4,        // crash + toms over the last bar
    modVerso = 1u << 5,       // sparser: fewer claps, open hats and crashes
    modCoro = 1u << 6,        // fuller: claps on 2 and 4, open hats on the offbeat, crash on every other bar
    modSixteenths = 1u << 7,  // closed hats on every sixteenth, at least
    modEighths = 1u << 8,     // closed hats on the eighths only
};
constexpr std::uint32_t allModifiers = (1u << 9) - 1;

const char* modifierName (std::uint32_t bit) noexcept; // "ghost notes"…; nullptr for none/several
std::string modsToText (std::uint32_t mods);

// --- the genres -----------------------------------------------------------------------------------------------------
struct PieceTemplate
{
    int velocity = 100;                                    // the piece's base velocity (1..127)
    std::array<std::uint8_t, stepsPerBar> probability {};  // 0..100 per sixteenth
};

struct Genre
{
    std::string family, id, name;
    int bpm = 120, swing = 0, human = 0;    // suggested tempo; swing and humanisation 0..100
    Accent accent = Accent::standard;
    bool tripletPush = false;               // the offbeat eighths pushed regardless of swing
    std::array<std::optional<PieceTemplate>, pieceCount> pieces;
    const PieceTemplate* piece (int piece) const noexcept;
};

struct GenreSet
{
    std::vector<Genre> genres;

    const Genre* find (std::string_view id) const noexcept;
    int indexOf (std::string_view id) const noexcept; // -1
    const Genre& at (int index) const noexcept;       // clamped to the last (an empty set: an empty genre)
    std::vector<std::string> families() const;         // first-appearance order
    std::vector<const Genre*> inFamily (std::string_view family) const;
    std::vector<const Genre*> listed() const;          // every genre, in file order

    static GenreSet builtin();
    // The compact text format of core/LynxGrooveGenres.cpp: one genre per line,
    //   family|id|name|bpm|swing|human|accent|triplet|piece=velocity:p0,…,p15;piece=…
    // ('#' and blank lines are skipped; error, when given, names the line and the reason).
    static std::optional<GenreSet> fromText (std::string_view text, std::string* error = nullptr);
};
const char* builtinGenreText() noexcept;

// --- the pattern ----------------------------------------------------------------------------------------------------
struct Spec
{
    int genre = 0;
    std::uint32_t mods = 0;
    int bars = 2;       // 1..maxBars
    int density = 50;   // 0..100; 50 = the template as written
    int accent = 50;    // 0..100; 50 = the profile as written
    std::string seed = "0";
};

struct Cell
{
    std::uint8_t velocity = 0; // 0 = no hit
    bool ghost = false;
    bool on() const noexcept { return velocity > 0; }
};

struct Pattern
{
    int bars = 2;
    std::array<std::array<Cell, maxSteps>, pieceCount> cell {};

    int steps() const noexcept { return bars * stepsPerBar; }
    int countOn() const noexcept;
    int signedVelocity (int piece, int step) const noexcept; // 0 empty, +velocity, −velocity for a ghost
    void clear() noexcept;
};

Pattern generate (const Spec& spec, const GenreSet& genres);

// --- performance: the pattern at a PPQ, swung and humanised ---------------------------------------------------------
struct Hit
{
    int tick = 0;
    int duration = sourceTicksPerStep;
    int piece = 0;
    int note = 36;
    int velocity = 100;
    bool ghost = false;
};

// The hits of `pattern` in time order, with swing, triplet push and the humanisation of `spec` applied (CAJA's
// displacement: the same seed, piece and step always give the same timing and velocity offset). `targetPpq` scales the
// engine's 480 PPQ to the caller's (960 for a Song; sourcePpq or any multiple works).
std::vector<Hit> hits (const Pattern& pattern, const Spec& spec, const GenreSet& genres, int targetPpq = sourcePpq);

// --- the seed -------------------------------------------------------------------------------------------------------
std::uint32_t seedFromText (std::string_view text) noexcept; // digits (<10 of them): the number; else FNV-1a
std::uint32_t randomSeed() noexcept;                         // SplitMix64 over the clock and a counter; 100000..999999999
} // namespace lynx::lyngroove
