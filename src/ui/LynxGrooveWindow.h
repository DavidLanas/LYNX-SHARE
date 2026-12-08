#pragma once

// "LYNX Groove" (round 190we; core/LynxGrooveSong.h, docs/analise/REA_rodada190wc-lyngroove.md §7): the window of the
// seed-driven drum engine beside FL's Loop Starter. A genre picked by family, a seed with a dice, density and accent,
// the nine modifiers and 1–8 bars; every control rewrites the beat in place (the same pattern, its channels kept), the
// grid shows what the pattern plays (ghost notes fainter, the playhead moving), Preview hears it and Send to Playlist
// puts the pattern in the song. The Loop Starter's own window and path are untouched.

#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>

#include "engine/AudioEngine.h"

namespace lynx::lyngrooveui
{
// Opens (or focuses) the "LYNX Groove" window.
void open (AudioEngine& engine);

// --snapshot: the window's content (after a "New beat" when `generate`), for the UI shots and tests.
std::unique_ptr<juce::Component> makeForSnapshot (AudioEngine& engine, bool generate);
} // namespace lynx::lyngrooveui
