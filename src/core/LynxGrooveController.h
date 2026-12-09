#pragma once

// The Maschine Mikro MK3's "Groove Machine" bridge into LYNX's own groove engine: while the groove mode is on, the
// controller's CCs and pads drive the groove (live hits, step edits, the groove master volume, gain / pan / mute of a
// drum cell) through Mk3Commands, instead of the host acting on the controller's CCs as ordinary mappings. No JUCE, no
// files, no allocation in the state: the translation is pure, so it can be driven from the MIDI thread's queue or the
// UI and tested without hardware. Ported from Lanzadera's controller/src/mk3.rs (the Groove Machine of the Caja /
// Bitwig-script lineage): CCs, PAD_NOTES and submodes DRUM / STEP / TRACK / CHORDS.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace lynx::lyngroove
{
enum class GrooveSubMode : std::uint8_t
{
    pad,    // the MK3's pads hit the groove (the script's DRUM)
    step,   // the MK3's pads edit the groove's steps (the script's STEP)
    mixer,  // the MK3's pads pick a groove cell to adjust (the script's TRACK)
    browser // the MK3's pads / encoder browse the groove's samples (the script's CHORDS)
};

enum class Mk3Mode : std::uint8_t
{
    perform, session, scene, mixer, stepEdit
};

// What the bridge decided the groove has to do (the LYNX-side counterpart of Lanzadera's ControlCmd).
struct Mk3Command
{
    enum class Kind : std::uint8_t
    {
        none,
        livePadOn, // pad + velocity: the groove hits that piece
        livePadOff,
        stepEdit, // piece + step: the groove's pattern is edited at that step
        grooveMasterVolume, // the groove master's volume
        gain, // the selected drum cell: gain
        pan, // the selected drum cell: pan
        mute, // the selected drum cell: mute
        play,
        stop,
        sceneLaunch, // launch a clip scene (the MK3's pads address the clip slots)
        launchClip, // launch the clip of a slot: scene + track
        selectClip, // launch the clip of a slot (the session pad's own action)
        stopClip, // stop the clip of a slot: track
        selectTrack, // the encoder: which pad / pattern the groove's pads address
        tapTempo,
        addMarker,
        markerPrev,
        markerNext,
        toggleArranger,
        toggleSolo,
        stopAll
    };
    Kind kind = Kind::none;
    int pattern = -1;          // the groove pattern the command acts on (the channel's groove pattern); −1 = the selected one
    int pad = -1;             // the MK3 pad the command is about (the piece the pad hits / edits / adjusts)
    int vel = 0;              // the pad's velocity (livePadOn), or the amount (volume / gain / pan)
    int piece = -1;           // the groove piece of a step edit
    int step = -1;            // the groove step of a step edit
    float value = 0.0f;      // the amount of a volume / gain / pan
    int scene = -1;           // the scene to launch / the scene of the clip to launch / stop
    int track = -1;           // the track (groove cell) a solo / stop / stopClip / launchClip refers to
    int delta = 0;            // a selectTrack delta from the encoder
};

// The MK3 Groove Machine bridge: controller state plus the CC / pad translation into groove commands. The state is
// the one the window and the engine share (the mode, the submode, the drum-cell parameter), so the MIDI thread can feed
// the CCs and the UI can read / set it while the groove mode is on.
class Mk3Bridge
{
public:
    Mk3Bridge () = default;

    bool grooveActive = false;
    GrooveSubMode grooveSubMode = GrooveSubMode::pad;
    bool drumCellParamActive = false;
    int drumCellSelPad = -1;
    std::array<std::uint8_t, 16> drumCellParamState { };
    Mk3Mode currentMode = Mk3Mode::session;
    bool shift = false;
    bool select = false;
    std::uint8_t sceneBank = 0;
    std::uint8_t selectedScene = 0;
    bool fixedVel = false;
    int grooveMarker = -1; // (round 190mg: the groove pattern's selected marker)

    void setGrooveMode (bool active);
    bool grooveMode () const noexcept { return grooveActive; }
    GrooveSubMode subMode () const noexcept { return grooveSubMode; }
    Mk3Mode mode () const noexcept { return currentMode; }
    bool shiftHeld () const noexcept { return shift; }

    // The MK3's controller numbers the Groove Machine owns (ported from Lanzadera's controller/src/mk3.rs).
    static constexpr int ccEncoder = 1;   // the encoder: relative, inverted; in the groove: drum cell or pattern step
    static constexpr int ccSlider = 9;   // the slider: the groove master's volume
    static constexpr int ccTap = 40;      // tap tempo / add marker
    static constexpr int ccPlay = 42;      // play / toggle arranger
    static constexpr int ccRec = 43;       // record: managed by the host (the bridge does not own it)
    static constexpr int ccStop = 44;      // stop all / stop clip
    static constexpr int ccShift = 45;     // the encoder's shift: fine
    static constexpr int ccFixedVel = 46; // fixed velocity
    static constexpr int ccPadMode = 47;  // the groove's drum mode
    static constexpr int ccKeyboard = 48; // the groove's track mode
    static constexpr int ccChords = 49;    // the groove's sample browser
    static constexpr int ccStep = 50;      // the groove's step mode
    static constexpr int ccScene = 51;     // launch scene / add marker
    static constexpr int ccPattern = 52;   // the groove's pattern: the pads hit it
    static constexpr int ccSolo = 57;      // solo the groove cell
    static constexpr int ccMute = 58;      // mute the groove cell
    static constexpr int ccVolume = 23;    // the drum-cell parameter's on / off (pad mode)
    static constexpr int ccFollow = 41;    // follow / toggle arranger
    static constexpr int ccLeft = 28;      // scene bank / marker previous
    static constexpr int ccRight = 29;     // scene bank / marker next

    std::vector<Mk3Command> handleCc (int cc, int value) noexcept;
    std::vector<Mk3Command> handlePadNoteOn (int note, int vel) noexcept;
    std::vector<Mk3Command> handlePadNoteOff (int note) noexcept;

    // The MK3's controller numbers the Groove Machine owns (the encoder, the slider, the drum-cell volume, the
    // transport / scene / pattern / submode / solo / mute / tempo / markers / follow switches…), and its sixteen pad
    // notes (as note links: the controller number 256 + key, round 190cs)
    bool ownsCc (int cc) const noexcept;
    bool ownsNote (int note) const noexcept;
    // The one command the next controller event of the Groove Machine maps to, while the groove mode is on (nullopt
    // when the groove is off or the event is not one of the Groove Machine's); the pad handlers consume the drum-cell
    // parameter state, so the bridge's own handlers are not const
    std::optional<Mk3Command> nextCommand (int cc, int value);

private:
    Mk3Command emit (Mk3Command::Kind kind, int pad = -1, int vel = 0, int piece = -1, int step = -1, float value = 0.0f,
                     int scene = -1, int track = -1, int delta = 0) noexcept;
};
} // namespace lynx::lyngroove
