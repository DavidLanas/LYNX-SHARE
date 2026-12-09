#include "ui/LynxGrooveWindow.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

#include "core/LynxGroove.h"
#include "core/LynxGrooveSong.h"
#include "ui/I18n.h"
#include "ui/Icons.h"
#include "ui/LoopStarterWindow.h"
#include "ui/Theme.h"
#include "ui/ToolWindow.h"
#include "ui/ValueControl.h"

namespace lynx::lyngrooveui
{
namespace
{
constexpr int windowWidth = 660;
constexpr int labelWidth = 60;

using lynx::lyngroove::GenreSet;
using lynx::lyngroove::Spec;

// The 53 built-in genres (the window's own set: it never reads the FL install, unlike the Loop Starter).
const GenreSet& genres()
{
    static const auto set = GenreSet::builtin();
    return set;
}

// The pattern the window edits: the current one when it is a LYNX Groove pattern, else -1.
int currentGroove (const Song& song)
{
    const auto p = song.currentPattern;
    return p >= 0 && p < (int) song.patterns.size() && ! song.patterns[(std::size_t) p].grooveGenre.empty() ? p : -1;
}

juce::String displayName (const std::string& text) { return juce::String::fromUTF8 (text.c_str()); }

// The notes of the beat as a grid: one row per piece it plays, the hits coloured by velocity and ghosts fainter, the bars
// numbered along the top and the playhead crossing it while the pattern plays. Read-only: the pattern is the engine's.
class GrooveGrid final : public juce::Component
{
public:
    void setPattern (const lynx::lyngroove::Pattern& newPattern)
    {
        pattern = newPattern;
        rows.clear();
        for (int piece = 0; piece < lynx::lyngroove::pieceCount; ++piece)
            for (int step = 0; step < pattern.steps(); ++step)
                if (pattern.cell[(std::size_t) piece][(std::size_t) step].on())
                {
                    rows.push_back (piece);
                    break;
                }
        repaint();
    }

    void setPlayhead (double tick)
    {
        if (std::abs (tick - playhead) > 0.5)
        {
            playhead = tick;
            repaint();
        }
    }

    // The playhead's tick within the pattern, or < 0 for none.
    void setPlaying (bool isPlaying, double position)
    {
        if (playing != isPlaying)
        {
            playing = isPlaying;
            repaint();
        }
        if (isPlaying)
            setPlayhead (position);
    }

    int contentHeight() const
    {
        return headerHeight + std::max (1, (int) rows.size()) * rowHeight + 4;
    }

    void paint (juce::Graphics& g) override
    {
        using namespace lynx::theme;
        g.fillAll (colour::bg0);
        auto area = getLocalBounds();
        const auto top = area.removeFromTop (headerHeight);
        g.setFont (font (type::caption));
        g.setColour (colour::textSecondary);
        g.drawText (tr ("Piece"), top.withWidth (labelWidth).reduced (6, 0), juce::Justification::centredLeft);

        const auto steps = std::max (1, pattern.steps());
        const auto grid = area.withTrimmedRight (2);
        const auto cellW = (float) std::max (1, grid.getWidth() - labelWidth) / (float) steps;

        // the bar numbers, one per bar
        for (int bar = 0; bar < pattern.bars; ++bar)
        {
            const auto x = (float) grid.getX() + labelWidth + (float) (bar * lynx::lyngroove::stepsPerBar) * cellW;
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> { x, (float) top.getY(), cellW * lynx::lyngroove::stepsPerBar, (float) top.getHeight() },
                        juce::Justification::centredLeft);
        }

        if (rows.empty())
        {
            g.setColour (colour::textSecondary);
            g.setFont (font (type::small));
            g.drawText (tr ("No hits: another seed or a higher density makes the beat."), area.withTrimmedLeft (labelWidth).reduced (6, 0),
                        juce::Justification::centredLeft);
            return;
        }

        // the pieces' rows
        for (int row = 0; row < (int) rows.size(); ++row)
        {
            const auto piece = rows[(std::size_t) row];
            const auto y = (float) (area.getY() + row * rowHeight);
            const auto line = juce::Rectangle<float> { (float) grid.getX(), y, (float) grid.getWidth(), (float) rowHeight };
            if (row % 2 == 1)
            {
                g.setColour (colour::bg1);
                g.fillRect (line);
            }
            const auto& info = lynx::lyngroove::pieceInfo (piece);
            g.setColour (colour::textPrimary);
            g.setFont (font (type::small));
            g.drawText (displayName (info.name), line.withWidth (labelWidth).reduced (6, 0), juce::Justification::centredLeft);

            for (int step = 0; step < steps; ++step)
            {
                const auto& cell = pattern.cell[(std::size_t) piece][(std::size_t) step];
                if (! cell.on())
                    continue;
                const auto x = line.getX() + labelWidth + (float) step * cellW;
                const auto cellArea = juce::Rectangle<float> { x, y + 2.0f, cellW - 1.0f, (float) rowHeight - 4.0f };
                const auto velocity = (float) cell.velocity / 127.0f;
                auto fill = colour::accent.withAlpha (cell.ghost ? 0.22f + 0.15f * velocity : 0.45f + 0.55f * velocity);
                g.setColour (fill);
                g.fillRoundedRectangle (cellArea, 1.5f);
            }
        }

        // bar and beat lines over the rows
        g.setColour (colour::gridStep);
        for (int step = 0; step < steps; step += 1)
        {
            if (step % 4 == 0)
                continue;
            const auto x = (float) grid.getX() + labelWidth + (float) step * cellW;
            g.drawVerticalLine (juce::roundToInt (x), (float) area.getY(), (float) area.getBottom());
        }
        for (int step = 0; step < steps; step += 4)
        {
            g.setColour (step % lynx::lyngroove::stepsPerBar == 0 ? colour::gridBar : colour::gridBeat);
            const auto x = (float) grid.getX() + labelWidth + (float) step * cellW;
            g.drawVerticalLine (juce::roundToInt (x), (float) area.getY(), (float) area.getBottom());
        }

        // the playhead
        if (playing && steps > 0)
        {
            const auto length = (double) steps * (double) lynx::ticksPerStep;
            const auto pos = length > 0.0 ? std::clamp (playhead, 0.0, length - 0.5) : 0.0;
            const auto x = (float) grid.getX() + labelWidth + (float) (pos / (double) lynx::ticksPerStep) * cellW;
            g.setColour (colour::playhead);
            g.drawVerticalLine (juce::roundToInt (x), (float) top.getY(), (float) area.getBottom());
        }
    }

private:
    static constexpr int headerHeight = 18, rowHeight = 14;
    lynx::lyngroove::Pattern pattern;
    std::vector<int> rows; // the pieces the beat plays, in kit order
    double playhead = 0.0;
    bool playing = false;
};

class LynxGroovePanel final : public juce::Component,
                              private juce::ChangeListener,
                              private juce::Timer
{
public:
    explicit LynxGroovePanel (AudioEngine& e) : engine (e)
    {
        const auto& set = genres();

        // the genres, grouped under their family's header (the family's genres in file order)
        int id = 1;
        for (const auto& family : set.families())
        {
            genreBox.addSectionHeading (displayName (family));
            for (const auto* g : set.inFamily (family))
            {
                genreBox.addItem (displayName (g->name) + "  " + juce::String (g->bpm) + " BPM", id++);
                genreIndices.push_back (set.indexOf (g->id));
            }
        }
        genreBox.onChange = [this] { controlChanged(); };
        ui::setHint (genreBox, tr ("LYNX Groove genre: its kit, probabilities, swing and tempo; picking one rewrites the beat"));
        if (genreBox.getNumItems() > 0)
            genreBox.setSelectedItemIndex (0, juce::dontSendNotification);
        addAndMakeVisible (genreBox);

        for (auto* label : { &seedLabel, &barsLabel })
        {
            label->setFont (theme::font (theme::type::small));
            label->setColour (juce::Label::textColourId, theme::colour::textSecondary);
            addAndMakeVisible (label);
        }
        seedLabel.setText (tr ("Seed"), juce::dontSendNotification);
        barsLabel.setText (tr ("Bars"), juce::dontSendNotification);

        seedBox.setFont (theme::font (theme::type::body));
        seedBox.setJustification (juce::Justification::centredLeft);
        seedBox.setSelectAllWhenFocused (true);
        seedBox.onFocusLost = [this] { controlChanged(); }; // (the beat follows a whole typed seed, not every keystroke)
        seedBox.onReturnKey = [this] { controlChanged(); };
        ui::setHint (seedBox, tr ("Seed: the same seed and settings always give the same beat; type any word"));
        addAndMakeVisible (seedBox);

        seedDice.onClick = [this] { rollSeed(); };
        ui::setHint (seedDice, tr ("A new random seed"));
        addAndMakeVisible (seedDice);

        for (int bar = 1; bar <= lynx::lyngroove::maxBars; ++bar)
            barsBox.addItem (juce::String (bar), bar);
        barsBox.setSelectedId (2, juce::dontSendNotification);
        barsBox.onChange = [this] { controlChanged(); };
        ui::setHint (barsBox, tr ("Pattern length in bars"));
        addAndMakeVisible (barsBox);

        auto prepareSlider = [this] (juce::Slider& slider, const juce::String& hint) {
            slider.setSliderStyle (juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 22);
            slider.setRange (0.0, 100.0, 1.0);
            slider.setValue (50.0, juce::dontSendNotification);
            slider.onValueChange = [this] { controlChanged(); };
            ui::setHint (slider, hint);
            addAndMakeVisible (slider);
        };
        prepareSlider (density, tr ("Density: how many of the possible hits the beat plays"));
        prepareSlider (accent, tr ("Accent: how much the profile lifts the safe hits"));

        for (int bit = 0; bit < 9; ++bit)
        {
            auto& toggle = modifiers[(std::size_t) bit];
            toggle.setButtonText (tr (lynx::lyngroove::modifierName (1u << bit)));
            toggle.onClick = [this] { controlChanged(); };
            ui::setHint (toggle, tr ("Modifier: rewrites the beat with it on or off"));
            addAndMakeVisible (toggle);
        }

        newBeatButton.setButtonText (tr ("New beat"));
        newBeatButton.onClick = [this] { newBeat(); };
        ui::setHint (newBeatButton, tr ("A new \"LYNX Groove\" pattern from these settings, with one channel per piece"));
        previewButton.setButtonText (tr ("Preview"));
        previewButton.onClick = [this] { togglePreview(); };
        ui::setHint (previewButton, tr ("Plays the beat in a loop (a second press stops it)"));
        sendButton.setButtonText (tr ("Send to Playlist"));
        sendButton.onClick = [this] { send(); };
        ui::setHint (sendButton, tr ("Places the beat's pattern in the Playlist at the playhead; the beat stays editable"));
        mk3Button.setButtonText (tr ("MK3 Groove"));
        mk3Button.setClickingTogglesState (true);
        mk3Button.setToggleState (engine.grooveMode(), juce::dontSendNotification);
        mk3Button.onClick = [this] {
            engine.setGrooveMode (mk3Button.getToggleState());
            updateMk3Info();
        };
        ui::setHint (mk3Button, tr ("Modo Groove Machine (MK3): con esto activo, los pads y controles del MK3 tocan y editan el groove"));
        mk3Button.setWantsKeyboardFocus (false);
        addAndMakeVisible (mk3Button);

        mk3InputBox.onChange = [this] { applyMk3InputSelection(); };
        ui::setHint (mk3InputBox, tr ("Entrada MIDI que controla el Groove (MK3). \"Cualquier entrada\" acepta todas."));
        addAndMakeVisible (mk3InputBox);
        refreshMk3Inputs();

        for (auto* b : std::initializer_list<juce::Component*> { &newBeatButton, &previewButton, &sendButton })
        {
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (b);
        }

        for (auto* label : { &densityLabel, &accentLabel })
        {
            label->setFont (theme::font (theme::type::small));
            label->setColour (juce::Label::textColourId, theme::colour::textSecondary);
            addAndMakeVisible (label);
        }
        densityLabel.setText (tr ("Density"), juce::dontSendNotification);
        accentLabel.setText (tr ("Accent"), juce::dontSendNotification);

        info.setFont (theme::font (theme::type::small));
        info.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        info.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (info);

        mk3Info.setFont (theme::font (theme::type::small));
        mk3Info.setColour (juce::Label::textColourId, theme::colour::textSecondary);
        mk3Info.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (mk3Info);

        addAndMakeVisible (grid);

        engine.addChangeListener (this);
        startTimerHz (24);

        // a fresh window starts on a random seed, so the first "New beat" is never the same as the last
        seedBox.setText (juce::String ((int) lynx::lyngroove::randomSeed()), juce::dontSendNotification);
        if (const auto p = currentGroove (engine.getSong()); p >= 0)
        {
            syncToPattern (engine.getSong());
            if (const auto spec = lynx::lyngroove::specOf (engine.getSong().patterns[(std::size_t) p], genres()))
                updatePreview (*spec);
        }
        else
            updatePreview (specFromControls());
        updateInfo();
        shown = fingerprint (engine.getSong());
    }

    ~LynxGroovePanel() override
    {
        stopTimer();
        engine.removeChangeListener (this);
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::colour::bg2); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        auto line = r.removeFromTop (26);
        line.removeFromLeft (labelWidth);
        genreBox.setBounds (line.removeFromLeft (220));
        line.removeFromLeft (8);
        newBeatButton.setBounds (line.removeFromLeft (90));
        line.removeFromLeft (6);
        previewButton.setBounds (line.removeFromLeft (90));
        line.removeFromLeft (6);
        sendButton.setBounds (line.removeFromLeft (140));
        r.removeFromTop (6);

        line = r.removeFromTop (26);
        line.removeFromLeft (labelWidth);
        seedLabel.setBounds (line.removeFromLeft (40));
        seedBox.setBounds (line.removeFromLeft (150));
        line.removeFromLeft (6);
        seedDice.setBounds (line.removeFromLeft (30));
        line.removeFromLeft (10);
        barsLabel.setBounds (line.removeFromLeft (34));
        barsBox.setBounds (line.removeFromLeft (64));
        line.removeFromLeft (12);
        mk3Button.setBounds (line.removeFromLeft (96));
        line.removeFromLeft (6);
        mk3InputBox.setBounds (line.removeFromLeft (210));
        r.removeFromTop (6);

        line = r.removeFromTop (24);
        line.removeFromLeft (labelWidth);
        densityLabel.setBounds (line.removeFromLeft (54));
        density.setBounds (line.removeFromLeft (220));
        line.removeFromLeft (8);
        accentLabel.setBounds (line.removeFromLeft (50));
        accent.setBounds (line.removeFromLeft (220));
        r.removeFromTop (6);

        // the nine modifiers: three columns of three
        auto mods = r.removeFromTop (72);
        const auto columnWidth = mods.getWidth() / 3;
        for (int bit = 0; bit < 9; ++bit)
        {
            const auto column = bit % 3, row = bit / 3;
            auto cell = juce::Rectangle<int> { mods.getX() + column * columnWidth, mods.getY() + row * 24, columnWidth, 24 }.reduced (2, 1);
            modifiers[(std::size_t) bit].setBounds (cell);
        }
        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (20);
        mk3Info.setBounds (bottom.removeFromRight (220));
        info.setBounds (bottom);
        r.removeFromBottom (6);
        grid.setBounds (r);
    }

    int idealHeight() const
    {
        return 10 + 26 + 6 + 26 + 6 + 24 + 6 + 72 + 6 + grid.contentHeight() + 6 + 20 + 10;
    }

    // "New beat": a new pattern from the window's settings (also the brand pass / UI shots' way in).
    void newBeat()
    {
        const auto spec = specFromControls();
        int p = -1;
        engine.editSong ([&] (Song& s) { p = lynx::lyngroove::apply (s, spec, genres(), options()); });
        if (p >= 0)
        {
            syncToPattern (engine.getSong());
            updatePreview (spec);
            updateInfo();
            shown = fingerprint (engine.getSong());
        }
    }

private:
    Spec specFromControls() const
    {
        Spec spec;
        const auto index = genreBox.getSelectedItemIndex();
        spec.genre = index >= 0 && index < (int) genreIndices.size() ? genreIndices[(std::size_t) index] : 0;
        spec.seed = seedBox.getText().toStdString();
        spec.bars = std::clamp (barsBox.getSelectedId(), 1, lynx::lyngroove::maxBars);
        spec.density = (int) std::lround (density.getValue());
        spec.accent = (int) std::lround (accent.getValue());
        for (int bit = 0; bit < 9; ++bit)
            if (modifiers[(std::size_t) bit].getToggleState())
                spec.mods |= 1u << bit;
        return spec;
    }

    void syncToPattern (const Song& song)
    {
        const auto p = currentGroove (song);
        if (p < 0)
            return;
        const auto spec = lynx::lyngroove::specOf (song.patterns[(std::size_t) p], genres());
        if (! spec)
            return;
        const auto index = genreIndices.empty()
                               ? 0
                               : (int) std::distance (genreIndices.begin(), std::find (genreIndices.begin(), genreIndices.end(), spec->genre));
        if (index >= 0 && index < (int) genreIndices.size())
            genreBox.setSelectedItemIndex (index, juce::dontSendNotification);
        seedBox.setText (displayName (spec->seed), juce::dontSendNotification);
        barsBox.setSelectedId (spec->bars, juce::dontSendNotification);
        density.setValue (spec->density, juce::dontSendNotification);
        accent.setValue (spec->accent, juce::dontSendNotification);
        for (int bit = 0; bit < 9; ++bit)
            modifiers[(std::size_t) bit].setToggleState ((spec->mods & (1u << bit)) != 0, juce::dontSendNotification);
    }

    void updatePreview (const Spec& spec)
    {
        grid.setPattern (lynx::lyngroove::generate (spec, genres()));
        const auto h = idealHeight();
        if (getHeight() != h)
            setSize (getWidth() > 0 ? getWidth() : windowWidth, h);
        resized();
        repaint();
    }

    bool isPreviewing() const
    {
        const auto& song = engine.getSong();
        const auto p = currentGroove (song);
        return engine.getTransport().playing.load() && p >= 0 && song.mode == PlayMode::pattern && song.currentPattern == p;
    }

    void refreshMk3Inputs()
    {
        const auto inputs = engine.getActiveMidiInputsWithPorts();
        juce::String fp;
        for (const auto& in : inputs)
            fp += in.name + "|" + juce::String (in.port) + ";";
        const auto selectedPort = engine.grooveDevicePort();
        fp += "#" + juce::String (selectedPort);
        if (fp == mk3InputsFingerprint)
            return;
        mk3InputsFingerprint = fp;
        mk3InputPorts.clear();
        mk3InputBox.clear (juce::dontSendNotification);
        mk3InputBox.addItem (tr ("Cualquier entrada MIDI"), 1);
        int id = 2;
        int toSelect = 1;
        for (const auto& in : inputs)
        {
            mk3InputBox.addItem (in.name + " (puerto " + juce::String (in.port) + ")", id);
            mk3InputPorts.push_back ({ id, in.port });
            if (selectedPort >= 0 && in.port == selectedPort)
                toSelect = id;
            ++id;
        }
        mk3InputBox.setSelectedId (toSelect, juce::dontSendNotification);
    }

    void applyMk3InputSelection()
    {
        const auto id = mk3InputBox.getSelectedId();
        if (id <= 1)
        {
            engine.setGrooveDevicePort (-1);
            engine.setGrooveDeviceName ({});
            engine.sendGrooveFeedback();
            return;
        }
        for (const auto& it : mk3InputPorts)
            if (it.first == id)
            {
                engine.setGrooveDevicePort (it.second);
                // store name for feedback (best-effort)
                const auto inputs = engine.getActiveMidiInputsWithPorts();
                for (const auto& in : inputs)
                    if (in.port == it.second)
                        engine.setGrooveDeviceName (in.name.toStdString());
                engine.sendGrooveFeedback();
                return;
            }
        engine.setGrooveDevicePort (-1);
        engine.setGrooveDeviceName ({});
        engine.sendGrooveFeedback();
    }

    void updateMk3Info()
    {
        const bool on = engine.grooveMode();
        mk3Button.setToggleState (on, juce::dontSendNotification);
        if (! on)
        {
            mk3Info.setText (tr ("MK3: apagado"), juce::dontSendNotification);
            return;
        }
        const auto& b = engine.grooveBridge();
        juce::String mode;
        switch (b.subMode())
        {
            case lynx::lyngroove::GrooveSubMode::pad:     mode = "Pad"; break;
            case lynx::lyngroove::GrooveSubMode::step:    mode = "Step"; break;
            case lynx::lyngroove::GrooveSubMode::mixer:   mode = "Mixer"; break;
            case lynx::lyngroove::GrooveSubMode::browser: mode = "Browser"; break;
        }
        mk3Info.setText (tr ("MK3: activo") + " · " + mode, juce::dontSendNotification);
    }

    void updateInfo()
    {
        const auto& song = engine.getSong();
        const auto p = currentGroove (song);
        info.setText (p >= 0 ? displayName (song.patterns[(std::size_t) p].name) + "  ·  " + juce::String (juce::roundToInt (song.bpm)) + " BPM"
                             : tr ("The current pattern is not a LYNX Groove pattern: New beat makes one."),
                      juce::dontSendNotification);
        sendButton.setEnabled (p >= 0);
        previewButton.setButtonText (isPreviewing() ? tr ("Stop") : tr ("Preview"));
        updateMk3Info();
    }

    // What the window last showed: the async change that follows one of its own edits finds it unchanged and does not
    // write the controls back (so typing a seed is never interrupted mid-word).
    static juce::String fingerprint (const Song& song)
    {
        const auto p = currentGroove (song);
        if (p < 0)
            return "-:" + juce::String ((int) song.patterns.size()) + ":" + juce::String ((int) song.channels.size());
        const auto& pattern = song.patterns[(std::size_t) p];
        return juce::String (p) + ":" + displayName (pattern.name) + ":" + displayName (pattern.grooveGenre) + ":"
               + displayName (pattern.grooveSeed) + ":" + juce::String ((int) pattern.grooveMods) + ":"
               + juce::String (pattern.grooveDensity) + ":" + juce::String (pattern.grooveAccent) + ":"
               + juce::String (pattern.lengthTicks) + ":" + juce::String ((int) song.channels.size());
    }

    void controlChanged()
    {
        if (refreshing)
            return;
        const auto spec = specFromControls();
        const auto p = currentGroove (engine.getSong());
        if (p >= 0)
        {
            refreshing = true;
            engine.editSong ([&] (Song& s) { lynx::lyngroove::regenerate (s, p, spec, genres(), options()); }, false);
            refreshing = false;
            shown = fingerprint (engine.getSong());
        }
        updatePreview (spec);
        updateInfo();
    }

    void rollSeed()
    {
        seedBox.setText (juce::String ((int) lynx::lyngroove::randomSeed()), juce::dontSendNotification);
        controlChanged();
    }

    lynx::lyngroove::ApplyOptions options()
    {
        lynx::lyngroove::ApplyOptions opts;
        opts.library = loopstarterui::sources().library; // the local drum packs, else LYNX's built-in drums
        return opts;
    }

    void togglePreview()
    {
        const auto spec = specFromControls();
        int p = currentGroove (engine.getSong());
        if (isPreviewing())
        {
            engine.stop();
            updateInfo();
            return;
        }
        if (p < 0) // (the first preview makes the beat, as New beat does)
        {
            engine.editSong ([&] (Song& s) { p = lynx::lyngroove::apply (s, spec, genres(), options()); });
            if (p < 0)
                return;
            syncToPattern (engine.getSong());
            updatePreview (spec);
            shown = fingerprint (engine.getSong());
        }
        engine.editSong ([p] (Song& s) {
            s.mode = PlayMode::pattern;
            s.currentPattern = p;
        }, false);
        engine.seek (0.0);
        engine.play();
        updateInfo();
    }

    void send()
    {
        const auto p = currentGroove (engine.getSong());
        if (p < 0)
            return;
        const auto at = engine.getTransport().positionTicks.load();
        int track = -1;
        engine.editSong ([&] (Song& s) { track = lynx::lyngroove::sendToPlaylist (s, p, (std::int64_t) at); });
        if (track < 0)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Failed to insert track"),
                                                    tr ("There aren't enough empty playlist tracks available."));
        updateInfo();
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (! refreshing)
            refresh();
    }

    void timerCallback() override
    {
        const auto p = currentGroove (engine.getSong());
        const auto playing = isPreviewing();
        const auto length = p >= 0 ? (double) std::max<std::int64_t> (1, engine.getSong().patterns[(std::size_t) p].lengthTicks) : 1.0;
        auto position = engine.getTransport().positionTicks.load();
        if (length > 0.0)
            position = std::fmod (position, length);
        grid.setPlaying (playing, position);
        if (playing != lastPreviewing)
        {
            lastPreviewing = playing;
            updateInfo();
        }
        refreshMk3Inputs();
        updateMk3Info();
        if (engine.grooveMode())
            engine.sendGrooveFeedback();
    }

    void refresh()
    {
        const auto& song = engine.getSong();
        const auto now = fingerprint (song);
        if (now == shown && currentGroove (song) >= 0)
        {
            updateInfo();
            return;
        }
        refreshing = true;
        const auto p = currentGroove (song);
        if (p >= 0)
        {
            syncToPattern (song);
            if (const auto spec = lynx::lyngroove::specOf (song.patterns[(std::size_t) p], genres()))
                updatePreview (*spec);
        }
        else
        {
            updatePreview (specFromControls());
        }
        updateInfo();
        shown = fingerprint (song);
        refreshing = false;
    }

    AudioEngine& engine;
    juce::ComboBox genreBox;
    std::vector<int> genreIndices; // item index -> genre index in the set
    juce::TextEditor seedBox;
    juce::Label seedLabel, barsLabel;
    IconButton seedDice { "lynxGrooveSeed", Icon::dice };
    juce::ComboBox barsBox;
    juce::Slider density, accent;
    juce::Label densityLabel, accentLabel;
    std::array<juce::ToggleButton, 9> modifiers;
    juce::TextButton newBeatButton, previewButton, sendButton;
    juce::TextButton mk3Button;
    juce::ComboBox mk3InputBox;
    juce::Label info, mk3Info;
    GrooveGrid grid;
    std::vector<std::pair<int, int>> mk3InputPorts; // combo id -> MIDI port
    juce::String mk3InputsFingerprint;
    juce::String shown;
    bool refreshing = false;
    bool lastPreviewing = false;
};
} // namespace

void open (AudioEngine& engine)
{
    auto panel = std::make_unique<LynxGroovePanel> (engine);
    panel->setSize (windowWidth, panel->idealHeight());
    openToolWindow (std::move (panel), tr ("LYNX Groove"), "lynx-groove");
}

std::unique_ptr<juce::Component> makeForSnapshot (AudioEngine& engine, bool generate)
{
    auto panel = std::make_unique<LynxGroovePanel> (engine);
    if (generate)
        panel->newBeat();
    panel->setSize (windowWidth, panel->idealHeight());
    return panel;
}
} // namespace lynx::lyngrooveui
