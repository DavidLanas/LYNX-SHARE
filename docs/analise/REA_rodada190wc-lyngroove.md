# Round 190wc — "LYNX Groove": a seed-driven drum engine beside the Loop Starter

Scope: a prototype engine of LYNX's own for a later integration, asked for after the comparison with CAJA Groove
Maschine (2026-12-08). On Linux there is no FL Studio, so the built-in Loop Starter is limited to 8 genres and 4 rhythm
families; this engine gives 53 genres and a pattern that is *generated*, not copied from a preset. It is additive: no
line of `core/LoopStarter.*` changes, so FL's Loop Starter path stays exactly as it was, and the UI does not reach the
engine yet (round 190wd added its Song side; a later round adds the window).

## 1. What is in the repository

| File | What |
|---|---|
| `src/core/LynxGroove.h` | The API: `GenreSet`, `Genre`, `Spec`, `Pattern`, `Hit`, the modifiers and the seed. No JUCE, no files. |
| `src/core/LynxGroove.cpp` | The engine: probability tables, the draws, the modifiers, swing/humanisation, the compact text parser. |
| `src/core/LynxGrooveGenres.cpp` | The 53 genres (7 families), embedded as compact text. |
| `src/core/LynxGrooveSong.h/.cpp` | Phase 1 (round 190wd): `apply()` turns a `Spec` into a `Pattern` plus its channels; `specOf()` reads the settings back. |
| `tests/LynxGrooveTests.inc` | 9 tests, 10 359 checks, including 16 golden hashes taken from CAJA's own engine and the Song side's apply. |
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

The engine tests alone were also run standalone while it was a prototype (`g++ -std=c++20 -O2 -ffp-contract=off -Isrc
-Itests src/core/LynxGroove.cpp src/core/LynxGrooveGenres.cpp harness.cpp`). `lynx_tests` includes the same file — now with
the two Song-side tests, which need the model — so CI runs all nine with everything else: 10 359 checks, 0 failures.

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

Phase 2 — UI. A "LYNX Groove" page or a tab in the Loop Starter window: genre picker grouped by family, seed box with a
dice (`randomSeed`), density and accent sliders, the nine modifier toggles, bars 1–8, Preview / Send to Playlist, and a
grid with ghost hits in a quieter colour. A seed typed back reopens the exact beat.

Phase 3 — sharing. The five settings already travel in an Online session's document (they are in the editable allowlist);
a `.flp` export could keep them in LYNX's own properties, and the Browser's beat entries would list the 53 genres
(`FactoryContent` already lists Loop Starter's genres).

Open decisions for the owner: whether the genre table becomes a user-editable file (the parser is ready), whether the
pieces above the built-in kit get real samples or are hidden without them, and whether the Loop Starter window hosts the
new engine or a separate window does.

## 8. Known limits

- No UI yet: the engine is reachable from the tests, `groovewrite` and `lyngroove::apply()` (phase 1). That is
  deliberate (isolated prototype).
- The 25 pieces assume a drum machine with a pad per piece; phase 1 gives each played piece its own channel, with the
  Loop Starter's one-shot library when the caller passes one and the built-in drums otherwise.
- Regenerating a pattern in place (its notes following an edited seed or density) is phase 2: for now `specOf()`
  reads the settings back and `apply()` writes a new pattern.
- `seedFromText` follows CAJA: a text of 10+ digits is hashed, not read as a number (it is a string seed by then).
- Genre labels are proper names (Trap, Amapiano…), not translated; families are data strings, so a UI shows them as is.
