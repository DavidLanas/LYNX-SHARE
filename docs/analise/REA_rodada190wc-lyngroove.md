# Round 190wc — "LYNX Groove": a seed-driven drum engine beside the Loop Starter

Scope: a prototype engine of LYNX's own for a later integration, asked for after the comparison with CAJA Groove
Maschine (2026-12-08). On Linux there is no FL Studio, so the built-in Loop Starter is limited to 8 genres and 4 rhythm
families; this engine gives 53 genres and a pattern that is *generated*, not copied from a preset. It is additive: no
line of `core/LoopStarter.*` changes, so FL's Loop Starter path stays exactly as it was. Round 190wd added its Song side;
round 190we adds the "LYNX Groove" window (Tools menu), the in-place regeneration and Send to Playlist.

## 1. What is in the repository

| File | What |
|---|---|
| `src/core/LynxGroove.h` | The API: `GenreSet`, `Genre`, `Spec`, `Pattern`, `Hit`, the modifiers and the seed. No JUCE, no files. |
| `src/core/LynxGroove.cpp` | The engine: probability tables, the draws, the modifiers, swing/humanisation, the compact text parser. |
| `src/core/LynxGrooveGenres.cpp` | The 53 genres (7 families), embedded as compact text. |
| `src/core/LynxGrooveSong.h/.cpp` | The Song side: `apply()` turns a `Spec` into a `Pattern` plus its channels, `regenerate()` rewrites it in place, `specOf()` reads the settings back, `sendToPlaylist()` places a clip (rounds 190wd/190we). |
| `src/ui/LynxGrooveWindow.h/.cpp` | Round 190we: the "LYNX Groove" window (genre picker, seed and dice, density/accent, the nine modifiers, bars, grid, Preview, Send to Playlist). |
| `tests/LynxGrooveTests.inc` | The engine's, the Song side's and the window's model tests, including 16 golden hashes taken from CAJA's own engine. |
| `tools/groovewrite.cpp` | `groovewrite`: lists the genres and writes a seed's pattern as a `.mid`, to audition it in any DAW. |
| `CMakeLists.txt` | The three core sources in `lynx_core`; `groovewrite` under `LYNX_BUILD_TOOLS` (on by default). |
| `tests/tests.cpp` | `#include "LynxGrooveTests.inc"` beside the Loop Starter's tests. |

Provenance: the engine and the genre tables are ported from **CAJA Groove Maschine** (`core/src/pattern.rs`,
`timing.rs`, `rng.rs`, `core/data/genres.json`; GPL-3.0-or-later, its `LICENSE` file AGPLv3). LYNX is AGPL-3.0-or-later,
so the combination is allowed; the port keeps the original ids, probabilities and arithmetic so the golden hashes match.
The port is not a copy of files: the C++ is LYNX's, JUCE-free, with the text format and the seed helpers new.

## 2. The model

- A **genre** is a family, an id, a display name, a suggested tempo, `swing` and `human` (0–100), an accent profile, an
  optional triplet push, and up to 25 **piece templates**.
- A **piece template** is a base velocity plus **16 probabilities (0–100)**, one per sixteenth. The 25 pieces are CAJA's,
  in CAJA's order (the index enters the tables and the humanise hash): kick, snare, closed/open hat, their "second" and
  soft variants, egg, clap, rim, ride, shaker, three toms, crash, cowbell, congas, clave, timbales, güiro, tambourine.
- `generate(spec, set)` draws three numbers per piece and step, in CAJA's exact order, from **mulberry32** seeded with
  `seedFromText(spec.seed)`. The first 20 pieces use the original stream; pieces 20–24 (clave, timbales, güiro,
  tambourine) use a second stream, so the original genres keep the original patterns. Then, in this order: half-time,
  fill, choke (an open hat silences the closed hat of its step).
- `density` (0–100) scales the probabilities around 50 (`factor = 1 + (density − 50)/50 × 0.75`, with CAJA's guard for
  probabilities ≥ 97 so a strong hit is not eroded at moderate densities). `accent` (0–100) scales the accent profile
  (50 = as written).
- `hits(pattern, spec, set, ppq)` turns the cells into performance: swing on the odd steps (and +90 ticks on the shuffle's
  step 2), triplet push, and a deterministic humanisation — `mulberry32(FNV-1a("seed:piece:step") ^ 0x9E3779B9)` moves the
  timing by at most ±18 ticks and the velocity by ±16, the same on every run and platform. Note lengths are cut when the
  same note comes back (CAJA's `build_hits`). `ppq` scales 480 to the caller's (960 in a Song).

The nine modifiers (CAJA's bits, same order): `ghost` (quiet hits where the probability is low), `halftime`, `shuffle`,
`syncopado`, `fill` (crash + toms over the last bar), `verso` (sparser), `coro` (fuller: claps on 2 and 4, open hats on
the offbeat, crash every other bar), `sixteenths`, `eighths`.

## 3. The seed

- `seedFromText`: a text of digits shorter than 10 is that number; anything else is its FNV-1a (32-bit) hash. So
  `"12345"` and `"12345"` are the same beat, and so are `"verano"` and `"verano"` — on any machine.
- `randomSeed()`: SplitMix64 over the clock and a counter, 100000…999999999, the same range CAJA uses for its seed box.
- Stored since phase 1: the genre, the seed and the settings are fields of the `Pattern` and keys of the `.lynx` file
  (below), so a saved project reopens on the same beat. Re-generating it in place is phase 2.

## 4. The genres

53 genres in 7 families (first-appearance order): Soul y R&B (10), Afro (2), Urbano (6), Electrónica (15), Caribe y
Latinoamérica (11), Rock y otros (6), Jazz y Brasil (3). 4–10 pieces per genre (average 6.4); tempo 66–180 BPM; swing
0–80. `--list` prints them with their tempo.

The data is one line per genre, in `src/core/LynxGrooveGenres.cpp`:

```
family|id|name|bpm|swing|human|accent|triplet|piece=velocity:p0,…,p15;piece=…
```

`GenreSet::fromText` validates every line (unknown piece, probability out of 0–100, wrong count, duplicate id, unknown
accent) and returns the line number on failure, so the table can move to a user-editable file later without changing
the engine. The order is the picker's.

## 5. Proof: the tests and the golden hashes

`tests/LynxGrooveTests.inc` covers:

| Test | What it locks |
|---|---|
| `builtin_data` | 53 genres, 7 families, 4–10 pieces each, tempo 66–180, swing 0–80, human 6–34, unique ids, every genre has a kick; the embedded text parses back. |
| `caja_golden` | **16 cases** (8 families, 9 modifiers) against CAJA's own engine: the canonical pattern hash **and** the performance hash (swing + humanisation), plus the hit count. The reference values were produced by running CAJA's `generate_pattern` and `build_hits` over the same cases. |
| `seed` | digits vs FNV, empty text, determinism, different seeds differ, `randomSeed` range. |
| `density_and_bars` | density 0 < 50 < 100, bars clamp 1–8, hits inside the loop, an out-of-range genre clamps. |
| `modifiers` | fill's crash/toms/snares, half-time's backbeat removal (a ghost stays, as in CAJA), choke, ghost count, verse ≤ plain ≤ chorus for all 53 genres, eighths only on even steps. |
| `hits` | order, ranges, 480→960 scaling, swing offsets (48/90 ticks), humanisation bounded (±18 ticks, ±16 velocity), same seed = same performance. |
| `text_format` | every parser error names the line; a minimal genre generates; the modifier names. |
| `song_apply` (190wd) | `apply()` adds one pattern (name, five settings, length, tempo) and one channel per piece played, all on the "LYNX Groove" insert; the notes are `hits()` at PPQ 960 (count, starts, velocity, channel); `specOf()` reads the settings and the bars back; a plain pattern is not one; a second pattern is #2; the same spec gives the same pattern and kit. |
| `song_library` (190wd) | a `loopstarter::Library` supplies the one-shots (sampler + path, no repeated sample for the two kicks), a category without a sample stays on the built-in drum, `setTempo` off leaves the tempo, and every piece has a LYNX kit category. |
| `song_regenerate` (190we) | `regenerate()` keeps the pattern (index, name, size) and rewrites its notes and settings; a piece the beat starts playing gains a channel, one it stops playing loses it, every other channel keeps its sample and place; bars, density, accent and genre changes rewrite the beat; a plain pattern is refused; deleting the pattern frees its channels. |
| `song_send_to_playlist` (190we) | a clip of the pattern on the first free track over its span (the next track when the span is taken), the pattern keeps its settings and channel markers, a later regeneration rewrites what the clips play, and a plain pattern is refused. |

The engine tests alone were also run standalone while it was a prototype (`g++ -std=c++20 -O2 -ffp-contract=off -Isrc
-Itests src/core/LynxGroove.cpp src/core/LynxGrooveGenres.cpp harness.cpp`). `lynx_tests` includes the same file — now with
the two Song-side tests, which need the model, and the window's round 190we model tests — so CI runs all of them with
everything else. The round's own suite runs 11 tests / 10 649 checks (`lynx_tests --filter lyngroove190`), all green: the
engine locked the 16 golden hashes of CAJA's own engine, and the window's round 190we model tests close the loop of the
in-place regeneration and of Send to Playlist.

## 6. Auditioning it

```
# the genre list with tempos
groovewrite --list

# a trap loop from the seed "verano", with a chorus and a fill, plus the step grid
groovewrite --genre trap --seed verano --bars 4 --mods chorus,fill --grid trap-verano.mid

# one .mid per genre (fast check of the 53)
groovewrite --all /tmp/lyngroove --bars 2
```

The `.mid` is format 0, one track, drums on channel 10 (note = the piece's kit note, C1 upwards), the genre's tempo and
4/4. The same arguments always give the same file.

## 7. Later rounds: integrating it

### Phase 1 — Song side (round 190wd, done, no UI)

`core/LynxGrooveSong.h/.cpp` bridges the engine and the model:

```cpp
int p = lynx::lyngroove::apply (song, spec);                    // the 53 built-in genres
int q = lynx::lyngroove::apply (song, spec, genres, options);   // a GenreSet of the caller's
std::optional<Spec> back = lynx::lyngroove::specOf (song.patterns[(std::size_t) p]);
```

`apply()` adds one `Pattern` and one channel per piece the beat plays. All channels go on a shared insert named
"LYNX Groove" (reused once it exists). The pattern's name is "LYNX Groove #N" unless `ApplyOptions::patternName` says
otherwise. `setTempo` (on by default) writes `song.bpm = genre.bpm` and leaves `song.swing` alone, because `hits()`
already baked the genre's swing into the ticks. `ApplyOptions::library` (a `loopstarter::Library`) supplies one-shots
through the Loop Starter's classifier; a missing category falls back on `loopstarter::builtinDrumFor`. The same spec
and library always produce the same pattern, channels and samples.

A `Pattern` carries `grooveGenre`, `grooveSeed`, `grooveMods`, `grooveDensity`, `grooveAccent` (a pattern property in
the `.lynx` file, absent = not a LYNX Groove pattern, like `loopStarterGenre`; they also travel in the remote session
document and make two patterns different in RackOps/TrackClips). The bars come back from `lengthTicks`, so no sixth
field is needed. `Pattern::notes` are written from `hits()` with `ppq = 960` (draws are 480, exact ×2): velocity
`/127`, `key = 60` (the built-in drums and a sampler at its root, as the Loop Starter writes them), one channel per
piece. The 25 pieces map to LYNX's kit:

| CAJA pieces | LYNX category (a one-shot of the library) | Built-in drum without samples |
|---|---|---|
| kick, kick2 | `kick` | Bass drum |
| snare, sn2 | `snare` | Snare |
| ch, ch2 | `closed hat` | Hat |
| oh, oh2 | `open hat` | Hat |
| clap | `clap` | Clap |
| rim | `rim` | Snare |
| ride | `ride` | Hat |
| crash | `crash` | Hat |
| shaker, egg, tambourine | `shaker` | Hat |
| tom1–3 | `tom` | Hat |
| cowbell | `cowbell` | Hat |
| congaH/L, timbalH/L | `hand drums` | Hat |
| clave, guiro | `percussion` | Hat |

Phase 2 — UI (round 190we, done). `ui/LynxGrooveWindow.h/.cpp` is the "LYNX Groove" window, opened from Tools ›
"LYNX Groove…" (the Loop Starter window and its FL path are untouched): the genre picker grouped by family, the seed box
with a dice (`randomSeed`), density and accent sliders, the nine modifier toggles, bars 1–8, New beat / Preview / Send to
Playlist, and a read-only grid (one row per piece the beat plays, the hits coloured by velocity, ghosts in a quieter
colour, the bars numbered and the playhead crossing it in Pattern mode). When the current pattern is a LYNX Groove pattern
the window loads it (`specOf`) and every control rewrites it in place: `regenerate(song, pattern, spec, genres, options)`
updates the settings and length, rewrites the notes, adds a channel for a piece the beat starts playing and removes the
channels (`ChannelDef::groovePattern`/`groovePiece`) of pieces it stops playing; every other channel keeps its sample,
mixer settings and place. A seed typed back reopens the exact beat. Preview plays the pattern in Pattern mode from its
start; Send to Playlist places a clip of it (`sendToPlaylist`, the Loop Starter's rule and error) and *keeps* the pattern a
LYNX Groove pattern, so the beat stays editable and the clip plays every later regeneration.

The channel markers follow the pattern ledger everywhere `loopStarterPattern` does: `Song::removePattern`, RackOps'
unused patterns/reorder/remap, TrackClips' uses/remap, LiveSession's cleanup, SessionIds, the remote pattern-edit shift,
the `.lynx` file ("groove": [pattern, piece]) and the remote channel allowlist ("groove"). Deleting the pattern turns its
channels into ordinary channels.

Phase 3 — sharing. The five settings already travel in an Online session's document (they are in the editable allowlist);
a `.flp` export could keep them in LYNX's own properties, and the Browser's beat entries would list the 53 genres
(`FactoryContent` already lists Loop Starter's genres).

Open decisions for the owner: whether the genre table becomes a user-editable file (the parser is ready), whether the
pieces above the built-in kit get real samples or are hidden without them, and whether a genre's tempo should follow a
pattern sent to the Playlist in Song mode (today `setTempo` writes the project tempo as phase 1 did).

## 8. Known limits

- The window always uses the 53 built-in genres and LYNX's local drum library (FL Studio's packs when installed, else
  the built-in drums); it does not read FL's Loop Starter genre files.
- The 25 pieces assume a drum machine with a pad per piece; each played piece gets its own channel, with the Loop
  Starter's one-shot library when the window passes one and the built-in drums otherwise.
- The grid is read-only: editing a step is the Piano Roll's job. The window writes the pattern from the seed and its
  settings, and a manual edit is overwritten by the next change of a control.
- Switching a channel's sample/category by hand is not offered here (the Loop Starter has its own per-channel menu);
  regenerating keeps the channel, so the sample picked once stays.
- `seedFromText` follows CAJA: a text of 10+ digits is hashed, not read as a number (it is a string seed by then).
- Genre labels are proper names (Trap, Amapiano…), not translated; families are data strings, so a UI shows them as is.
