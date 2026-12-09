#include "core/LynxGrooveController.h"

#include <algorithm>
#include <cmath>

namespace lynx::lyngroove
{
namespace
{
// The MK3's 16 pad notes (Lanzadera's PAD_NOTES, the groove's base-kit pads): pad i is the note at PAD_NOTES[i].
constexpr std::array<int, 16> padNotes { 48, 49, 50, 51, 44, 45, 46, 47, 40, 41, 42, 43, 36, 37, 38, 39 };

int padIndexOf (int note) noexcept
{
    for (int i = 0; i < 16; ++i)
        if (padNotes[(std::size_t) i] == note)
            return i;
    return -1;
}
} // namespace

void Mk3Bridge::setGrooveMode (bool active)
{
    grooveActive = active;
    if (! active)
    {
        grooveSubMode = GrooveSubMode::pad;
        drumCellParamActive = false;
        drumCellSelPad = -1;
        drumCellParamState.fill (0);
        grooveMarker = -1; // (round 190mg: the marker selection lives with the groove mode)
    }
}

Mk3Command Mk3Bridge::emit (Mk3Command::Kind kind, int pad, int vel, int piece, int step, float value, int scene, int track,
                           int delta) noexcept
{
    Mk3Command command;
    command.kind = kind;
    command.pad = pad;
    command.vel = vel;
    command.piece = piece;
    command.step = step;
    command.value = value;
    command.scene = scene;
    command.track = track;
    command.delta = delta;
    return command;
}

std::vector<Mk3Command> Mk3Bridge::handleCc (int cc, int value) noexcept
{
    std::vector<Mk3Command> out;
    const auto press = value > 0;
    switch (cc)
    {
        case Mk3Bridge::ccShift:
            shift = press;
            break;
        case Mk3Bridge::ccPlay:
            if (press)
                out.push_back (emit (shift ? Mk3Command::Kind::toggleArranger : Mk3Command::Kind::play));
            break;
        case Mk3Bridge::ccStop:
            if (press)
                out.push_back (emit (shift ? Mk3Command::Kind::stopClip : Mk3Command::Kind::stopAll));
            break;
        case Mk3Bridge::ccScene:
            if (press)
                out.push_back (emit (shift ? Mk3Command::Kind::addMarker : Mk3Command::Kind::sceneLaunch, -1, -1, -1, -1, 0.0f, static_cast<int> (selectedScene)));
            break;
        case Mk3Bridge::ccPattern:
            if (press)
            {
                currentMode = Mk3Mode::session;
                grooveSubMode = GrooveSubMode::pad;
            }
            break;
        case Mk3Bridge::ccPadMode:
            if (press)
                grooveSubMode = GrooveSubMode::pad; // the groove's drum mode
            break;
        case Mk3Bridge::ccStep:
            if (press)
            {
                currentMode = Mk3Mode::stepEdit;
                grooveSubMode = GrooveSubMode::step;
            }
            break;
        case Mk3Bridge::ccKeyboard:
            if (press)
            {
                currentMode = Mk3Mode::mixer;
                grooveSubMode = GrooveSubMode::mixer;
            }
            break;
        case Mk3Bridge::ccChords:
            if (press)
                grooveSubMode = GrooveSubMode::browser; // the groove's sample browser
            break;
        case Mk3Bridge::ccSolo:
            if (press)
                out.push_back (emit (Mk3Command::Kind::toggleSolo, -1, -1, -1, -1, 0.0f, -1, drumCellSelPad >= 0 ? drumCellSelPad : 0));
            break;
        case Mk3Bridge::ccMute:
            if (press)
                out.push_back (emit (Mk3Command::Kind::mute, -1, -1, -1, -1, 0.0f, -1, drumCellSelPad >= 0 ? drumCellSelPad : 0));
            break;
        case Mk3Bridge::ccTap:
            if (press)
                out.push_back (emit (shift ? Mk3Command::Kind::addMarker : Mk3Command::Kind::tapTempo));
            break;
        case Mk3Bridge::ccSlider:
            out.push_back (emit (Mk3Command::Kind::grooveMasterVolume, -1, -1, -1, -1, static_cast<float> (value) / 127.0f));
            break;
        case Mk3Bridge::ccVolume:
            if (press)
            {
                if (grooveActive && grooveSubMode == GrooveSubMode::pad)
                {
                    drumCellParamActive = ! drumCellParamActive;
                    if (! drumCellParamActive)
                    {
                        drumCellSelPad = -1;
                        drumCellParamState.fill (0);
                    }
                }
                else
                    out.push_back (emit (Mk3Command::Kind::grooveMasterVolume, -1, -1, -1, -1, 1.0f));
            }
            break;
        case Mk3Bridge::ccFixedVel:
            fixedVel = press;
            break;
        case Mk3Bridge::ccFollow:
            if (press && shift)
                out.push_back (emit (Mk3Command::Kind::toggleArranger));
            break;
        case Mk3Bridge::ccLeft:
            if (press)
            {
                if (shift)
                    out.push_back (emit (Mk3Command::Kind::markerPrev));
                else
                {
                    sceneBank = static_cast<std::uint8_t> (static_cast<int> (sceneBank) - 1);
                    if (selectedScene > 0)
                        --selectedScene;
                    out.push_back (emit (Mk3Command::Kind::sceneLaunch, -1, -1, -1, -1, 0.0f, static_cast<int> (selectedScene)));
                }
            }
            break;
        case Mk3Bridge::ccRight:
            if (press)
            {
                if (shift)
                    out.push_back (emit (Mk3Command::Kind::markerNext));
                else
                {
                    sceneBank = static_cast<std::uint8_t> (std::min (1u, static_cast<unsigned> (static_cast<int> (sceneBank) + 1u)));
                    if (selectedScene < 31)
                        ++selectedScene;
                    out.push_back (emit (Mk3Command::Kind::sceneLaunch, -1, -1, -1, -1, 0.0f, static_cast<int> (selectedScene)));
                }
            }
            break;
        default:
            break;
    }

    // the encoder: relative, inverted, shift = fine; in the groove it moves the selected drum cell or the pattern's step
    if (cc == Mk3Bridge::ccEncoder)
    {
        const auto raw = value >= 65 ? value - 128 : value;
        auto inc = -static_cast<int> (raw);
        inc = std::clamp (inc, -8, 8);
        if (inc != 0)
        {
            const auto fine = shift ? 0.25f : 1.0f;
            if (grooveActive && grooveSubMode == GrooveSubMode::pad && drumCellParamActive && drumCellSelPad >= 0)
            {
                const auto state = drumCellParamState[(std::size_t) drumCellSelPad];
                if (state == 1)
                    out.push_back (emit (Mk3Command::Kind::gain, drumCellSelPad, -1, -1, -1, static_cast<float> (inc) / 127.0f * fine));
                else if (state == 2)
                    out.push_back (emit (Mk3Command::Kind::pan, drumCellSelPad, -1, -1, -1, static_cast<float> (inc) / 64.0f * fine));
            }
            else if (grooveActive && grooveSubMode == GrooveSubMode::step)
                out.push_back (emit (Mk3Command::Kind::stepEdit, -1, -1, 0, static_cast<int> (inc), 0.0f));
            else if (grooveActive)
            {
                Mk3Command command;
                command.kind = Mk3Command::Kind::selectTrack;
                command.pad = drumCellSelPad >= 0 ? drumCellSelPad : 0;
                command.delta = shift ? (inc < 0 ? -1 : 1) : inc;
                out.push_back (command);
            }
        }
    }

    return out;
}

std::vector<Mk3Command> Mk3Bridge::handlePadNoteOn (int note, int vel) noexcept
{
    std::vector<Mk3Command> out;
    const auto pad = padIndexOf (note);
    if (pad < 0)
        return out;
    if (currentMode == Mk3Mode::session)
    {
        if (grooveActive)
        {
            if (grooveSubMode == GrooveSubMode::pad)
            {
                if (drumCellParamActive)
                {
                    const auto state = drumCellParamState[(std::size_t) pad];
                    if (state == 0)
                    {
                        drumCellParamState[(std::size_t) pad] = 1;
                        drumCellSelPad = pad;
                    }
                    else if (state == 1)
                    {
                        drumCellParamState[(std::size_t) pad] = 2;
                        drumCellSelPad = pad;
                    }
                    else if (state == 2)
                    {
                        drumCellParamState[(std::size_t) pad] = 3;
                        drumCellSelPad = -1;
                        out.push_back (emit (Mk3Command::Kind::mute, pad, -1, -1, -1, 0.0f, -1, pad));
                    }
                    else
                    {
                        drumCellParamState[(std::size_t) pad] = 0;
                        out.push_back (emit (Mk3Command::Kind::mute, pad, -1, -1, -1, 0.0f, -1, pad));
                    }
                }
                else
                    out.push_back (emit (Mk3Command::Kind::livePadOn, pad, vel));
            }
            else if (grooveSubMode == GrooveSubMode::step)
                out.push_back (emit (Mk3Command::Kind::stepEdit, pad, -1, pad, 0, 0.0f));
            else if (grooveSubMode == GrooveSubMode::browser)
                out.push_back (emit (Mk3Command::Kind::selectTrack, pad < 8 ? -1 : -2, -1, -1, -1, 0.0f, -1, pad < 8 ? -1 : -2));
        }
        else
        {
            const auto scene = static_cast<int> (sceneBank) * 16 + pad;
            Mk3Command command;
            command.kind = select ? Mk3Command::Kind::selectClip : (shift ? Mk3Command::Kind::stopClip : Mk3Command::Kind::launchClip);
            command.scene = scene;
            command.track = 0;
            out.push_back (command);
        }
        return out;
    }
    if (currentMode == Mk3Mode::scene)
    {
        out.push_back (emit (Mk3Command::Kind::sceneLaunch, -1, -1, -1, -1, 0.0f, static_cast<int> (sceneBank) * 16 + pad));
        return out;
    }
    if (currentMode == Mk3Mode::mixer)
    {
        out.push_back (emit (Mk3Command::Kind::selectTrack, pad));
        return out;
    }
    if (currentMode == Mk3Mode::stepEdit)
    {
        out.push_back (emit (Mk3Command::Kind::stepEdit, pad, -1, pad, 0, 0.0f));
        return out;
    }
    if (currentMode == Mk3Mode::perform)
    {
        out.push_back (emit (Mk3Command::Kind::livePadOn, pad, vel));
        return out;
    }
    return out;
}

std::vector<Mk3Command> Mk3Bridge::handlePadNoteOff (int note) noexcept
{
    std::vector<Mk3Command> out;
    const auto pad = padIndexOf (note);
    if (pad < 0)
        return out;
    if (grooveActive && grooveSubMode == GrooveSubMode::pad)
    {
        // the release of a live groove hit (the pad is the groove's piece)
        Mk3Command command;
        command.kind = Mk3Command::Kind::livePadOff;
        command.pad = pad;
        out.push_back (command);
        return out;
    }
    if (currentMode == Mk3Mode::perform)
        out.push_back (emit (Mk3Command::Kind::livePadOff, pad));
    return out;
}

bool Mk3Bridge::ownsCc (int cc) const noexcept
{
    // the controller numbers the Groove Machine owns: the encoder, the slider (the groove master), the drum-cell
    // volume, the transport / scene / pattern / submode / solo / mute / tempo / markers / follow switches, the fixed
    // velocity; the ones the Groove Machine does not own are no-ops (the host's own CCs keep their links)
    return cc == ccEncoder || cc == ccSlider || cc == ccVolume || cc == ccTap || cc == ccPlay || cc == ccStop
        || cc == ccShift || cc == ccFixedVel || cc == ccPadMode || cc == ccKeyboard || cc == ccChords || cc == ccStep
        || cc == ccScene || cc == ccPattern || cc == ccSolo || cc == ccMute || cc == ccFollow || cc == ccLeft
        || cc == ccRight;
}

bool Mk3Bridge::ownsNote (int note) const noexcept
{
    // the MK3's sixteen pad notes (Lanzadera's PAD_NOTES, the groove's base-kit pads)
    return padIndexOf (note) >= 0;
}

    std::optional<Mk3Command> Mk3Bridge::nextCommand (int cc, int value) // (round 190mg: the MK3 -> groove bridge)
{
    std::optional<Mk3Command> out;
    if (! grooveActive)
        return out; // (the groove mode is off: the host's own controller handling)
    if (cc >= 256 && cc <= 383 && ownsNote (cc - 256)) // (the MK3's pads are note links: the controller number 256 + key)
    {
        const auto note = cc - 256;
        if (value > 0)
        {
            const auto commands = handlePadNoteOn (note, value);
            out = commands.empty() ? std::optional<Mk3Command> (Mk3Command{}) : commands.front();
        }
        else
        {
            const auto released = handlePadNoteOff (note);
            if (! released.empty())
                out = released.front();
            else
                out = Mk3Command{}; // owned pad release with no action: consume it
        }
    }
    else if (ownsCc (cc))
    {
        // the Groove Machine owns the CC: the encoder, the slider, the transport switches…; the ones it does not own
        // are left to the host's own handling (the bridge only reads its own)
        const auto commands = handleCc (cc, value);
        if (! commands.empty())
            out = commands.back();
        else
            out = Mk3Command{}; // owned state-only CC (e.g. Shift): consume it, no groove action
    }
    return out;
}
} // namespace lynx::lyngroove
