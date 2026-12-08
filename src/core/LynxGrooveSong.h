#pragma once

// The Song side of "LYNX Groove" (round 190wd, phase 1 of docs/analise/REA_rodada190wc-lyngroove.md §7): turn a Spec
// into a pattern the Playlist can play. It is the bridge between the engine (core/LynxGroove.h) and the model
// (core/Song.h): a new pattern that remembers the genre, seed, modifiers, density and accent it came from, and one
// channel per piece of the kit, with the notes of hits() at LYNX's PPQ.
//
// No UI here: a later round's window calls these, exactly as LoopStarterWindow drives core/LoopStarter. The FL-exact
// Loop Starter keeps its own path (core/LoopStarter.*): a pattern of this engine is not a Loop Starter pattern and
// never becomes one. Pattern::grooveGenre is what marks it; the project file keeps the five settings, so a saved
// project reopens on the same beat and shares it again.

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

// The settings the pattern holds, its bars taken from lengthTicks (as the Loop Starter reads them back). nullopt when
// the pattern is not a LYNX Groove pattern (or its genre is not in `genres`); `spec.genre` is the index in that set.
std::optional<Spec> specOf (const lynx::Pattern& pattern, const GenreSet& genres);
std::optional<Spec> specOf (const lynx::Pattern& pattern);
} // namespace lynx::lyngroove
