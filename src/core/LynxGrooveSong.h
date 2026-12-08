#pragma once

// The Song side of "LYNX Groove" (round 190wd, phase 1 of docs/analise/REA_rodada190wc-lyngroove.md §7; in-place
// regeneration, round 190we): turn a Spec into a pattern the Playlist can play. It is the bridge between the engine
// (core/LynxGroove.h) and the model (core/Song.h): a new pattern that remembers the genre, seed, modifiers, density and
// accent it came from, and one channel per piece of the kit, with the notes of hits() at LYNX's PPQ.
//
// The FL-exact Loop Starter keeps its own path (core/LoopStarter.*): a pattern of this engine is not a Loop Starter
// pattern and never becomes one. Pattern::grooveGenre is what marks it; the project file keeps the five settings and
// every channel's piece, so a saved project reopens on the same beat and regenerates it. ui/LynxGrooveWindow drives
// apply() / regenerate() / sendToPlaylist().

#include <cstdint>
#include <optional>
#include <string>

#include "core/LoopStarter.h" // the one-shot Library and the built-in drums (both JUCE-free)
#include "core/LynxGroove.h"
#include "core/Song.h"

namespace lynx::lyngroove
{
// The LYNX drum one piece plays: a category of LoopStarter's Library ("kick", "closed hat"…), so the local one-shot
// library and the built-in drums both know it.
const char* kitCategory (int piece) noexcept;

// "LYNX Groove #N", N the first number no pattern is named with (the Loop Starter's rule, its own series).
std::string nextPatternName (const Song& song);

struct ApplyOptions
{
    std::string patternName; // "" = nextPatternName()
    bool setTempo = true;    // song.bpm = the genre's tempo; song.swing is left alone (the swing is already in the notes)
    // One-shots for the pieces, as the Loop Starter's window hands its library in; null, or a category it has no sample
    // of, falls back on the built-in drum (loopstarter::builtinDrumFor).
    const loopstarter::Library* library = nullptr;
};

// A new pattern (name, length bars × 16 steps, its groove* settings) plus one channel per piece the pattern uses, all
// on one shared mixer insert "LYNX Groove"; the notes are hits() at lynx::ppq (960). Returns the pattern index.
// The same spec and library always give the same pattern, channels and notes.
int apply (Song& song, const Spec& spec, const GenreSet& genres, const ApplyOptions& options = {});
// The same with the 53 built-in genres.
int apply (Song& song, const Spec& spec, const ApplyOptions& options = {});

// Rewrites the LYNX Groove pattern `pattern` from `spec` in place: the same pattern (name, index, clips, marker), its
// groove* settings and length updated, its notes regenerated. A piece the beat starts playing gets a new channel; the
// channels of pieces it stops playing are removed; every other channel keeps its sample, mixer settings and place.
// False when `pattern` is not a LYNX Groove pattern. The same spec and library always give the same notes.
bool regenerate (Song& song, int pattern, const Spec& spec, const GenreSet& genres, const ApplyOptions& options = {});
bool regenerate (Song& song, int pattern, const Spec& spec, const ApplyOptions& options = {});

// Places a clip of the pattern at `at` on the first Playlist track free over its length (FL's "There aren't enough
// empty playlist tracks available." when there is none, -1). The pattern keeps its groove* settings and its channels
// stay LYNX Groove channels, so the beat can still be regenerated or sent again.
int sendToPlaylist (Song& song, int pattern, std::int64_t at);

// The settings the pattern holds, its bars taken from lengthTicks (as the Loop Starter reads them back). nullopt when
// the pattern is not a LYNX Groove pattern (or its genre is not in `genres`); `spec.genre` is the index in that set.
std::optional<Spec> specOf (const lynx::Pattern& pattern, const GenreSet& genres);
std::optional<Spec> specOf (const lynx::Pattern& pattern);
} // namespace lynx::lyngroove
