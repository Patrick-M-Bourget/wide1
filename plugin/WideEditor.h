#pragma once
// One editor and processor for the standalone audition host and the insert.
#include <plugkit/ui/EditorShell.h>
#include <plugkit/ui/PluginFooter.h>
#include <plugkit/ui/ParameterTable.h>
#include <plugkit/ui/MeterLabel.h>
#include <plugkit/ui/PresetSettings.h>
#include <plugkit/ui/staple/Help.h>
#include <plugkit/ui/staple/controls/TextChip.h>
#include <plugkit/ui/staple/controls/ParseValue.h>
#include <plugkit/ui/UiScale.h>
#include <plugkit/ui/ValueText.h>
#include <plugkit/ui/OutputPopover.h>
#include <plugkit/ui/staple/Painting.h>
#include <plugkit/ui/staple/TipWatchdog.h>
#include <plugkit/ui/staple/controls/TypeIn.h>
#include "ProductPalette.h"
#include <plugkit/ui/staple/Layout.h>
#include <plugkit/ui/ReverbControls.h>
#include <plugkit/ui/staple/controls/PowerToggle.h>
#include <plugkit/ui/OutputMeter.h>
#include <plugkit/ui/staple/controls/ControlStrip.h>
#include <plugkit/ui/staple/controls/LabelledKnob.h>
#include <plugkit/ui/staple/controls/SegmentedSwitch.h>
#include <plugkit/ui/staple/controls/Wheel.h>
#include <plugkit/ui/staple/controls/ParameterRing.h>
using namespace plugkit::ui;
using namespace juce;

using Look = staple::Knob::Look;
namespace tokens = staple::tokens;
namespace refined = tokens::knob::refined;
namespace layout = tokens::layout;
namespace colours = tokens::colour;
namespace handles = tokens::handle;
constexpr int W = layout::editorSmallWidth, H = layout::editorSmallHeight;
// Wide1 keeps the Gallery's warm surface and ivory ink. Its coral accent
// comes from Staple's band-06 swatch.
static gallery::ProductPalette previewPalette (const String &args)
{
    if (args.contains ("--ice"))
        return gallery::resolvePalette ({gallery::navy, gallery::ice, gallery::ivory});
    auto theme = gallery::resolvePalette ({gallery::warm, gallery::amber, gallery::ivory});
    if (!args.contains ("--copper"))
        theme.accent = tokens::band[5];
    return theme;
}
static auto palette = previewPalette ({});
const auto &accent = palette.accent, &ivory = palette.ink, &muted = colours::text2;
#include "WideParameters.h"
#include "VoiceControls.h"
#include "StereoField.h"
#include "SingleStrip.h"
struct Panel final : Component
{
    WideProcessor &p;
    Session &session;
    Field field{p};
    OutputMeter meter{field.meters};
    MeterLabel out{"OUT"};
    staple::ControlStrip strip;
    staple::Wheel width{p.parameter ("width"), "Width", refined::wheelCompact, valueText::percent,
                        "Spread the doubles. At zero, both meet in the center."};
    bool editingWidth = false;
    // A deliberate Width edit returns an asymmetric layout to a centered pair.
    void connectWidth ()
    {
        auto &dial = width.knob ();
        dial.onDragStart = [this] {
            editingWidth = true;
            for (auto *a : {&field.left, &field.right})
                a->param ("pan").beginChangeGesture ();
        };
        dial.onValueChange = [this] {
            if (editingWidth)
                for (auto *a : {&field.left, &field.right})
                    p.set (vid (a->t, "pan"), 0);
            width.repaint ();
        };
        dial.onDragEnd = [this] {
            if (editingWidth)
                for (auto *a : {&field.left, &field.right})
                    a->param ("pan").endChangeGesture ();
            editingWidth = false;
        };
    }
    bool differentPitches () const { return field.left.value ("st") != field.right.value ("st"); }
    String pairText () const
    {
        return "L " + intervalText (field.left.value ("st")) + "    R " + intervalText (field.right.value ("st"));
    }
    // The physical position follows Left even when the displayed value is Mixed.
    // The two stored pitches stay independent until the user edits the pair.
    staple::Wheel pairPitch{
        p.parameter ("left_st"), "Pitch", refined::medium,
        [this] (double n) { return differentPitches () ? String ("Mixed") : intervalText (n); },
        "Set both voices in semitones. When mixed, the first step starts from Left. Power mutes the pair."};
    staple::ParameterRing trim{pairPitch.knob (), p.parameter ("left_level")};
    bool pairOn () const { return field.left.on () || field.right.on (); }
    void setPairPower (bool on)
    {
        const float n = on ? 1.f : 0.f;
        session.editHistory ().setAsOneEdit ({{&p.parameter ("left_power"), n}, {&p.parameter ("right_power"), n}});
    }
    // Plugkit already attaches Left to the control. Write Right only during a
    // user gesture on this control. The overlapping gestures share one undo.
    struct Match
    {
        bool editing = false;
        std::optional<double> typed;
    } pitchEdit, levelEdit, motionEdit, rateEdit, highEdit, lowEdit, detuneEdit;
    void matchOnEdit (KeyboardSlider &dial, Match &gesture, RangedAudioParameter &other, float direction = 1.f)
    {
        dial.parseTypedValue = [&gesture, parse = dial.parseTypedValue] (const String &text) {
            gesture.typed = parse ? parse (text) : std::nullopt;
            return gesture.typed;
        };
        dial.onDragStart = [&dial, &gesture, &other, direction] {
            gesture.editing = true;
            other.beginChangeGesture ();
            if (gesture.typed && std::abs (*gesture.typed - dial.getValue ()) < .00001)
                other.setValueNotifyingHost (other.convertTo0to1 (direction * float (*gesture.typed)));
            gesture.typed.reset ();
        };
        dial.onValueChange = [this, &gesture, &dial, &other, direction] {
            if (gesture.editing)
                other.setValueNotifyingHost (other.convertTo0to1 (direction * float (dial.getValue ())));
            pairPitch.repaint ();
        };
        dial.onDragEnd = [&gesture, &other] {
            if (gesture.editing)
                other.endChangeGesture ();
            gesture.editing = false;
        };
    }
    staple::SegmentedSwitch styles{"Style", styleNames, [this] (int i) { choose (i); }};
    staple::TextChip soloButton{"Solo", staple::TextChip::Look::filled};
    bool keyHeld = false;
    staple::TextChip mono{"Mono", staple::TextChip::Look::filled};
    staple::LabelledKnob timing{
        p.parameter ("delay_ms"),
        "Delay",
        refined::medium,
        {},
        "Set the average delay. Spread moves the sides apart. Shifted voices average at least 10 ms."};
    staple::ParameterRing spread{timing.knob (), p.parameter ("timing_spread")};
    using ValueKey = VoiceValue Voice::*;
    static String reading (const Voice &a, ValueKey key)
    {
        const RangedAudioParameter &d = (a.*key).dial;
        return d.getText (d.getValue (), 32);
    }
    bool mixed (ValueKey key) const { return reading (field.left, key) != reading (field.right, key); }
    String pairReading (ValueKey key) const { return mixed (key) ? String ("Mixed") : reading (field.left, key); }
    staple::LabelledKnob motion{field.left.motion.dial, "Motion", refined::medium,
                                [this] (double) { return pairReading (&Voice::motion); },
                                "Add pitch drift even at zero Detune. The ring controls speed. Delay stays steady."};
    staple::ParameterRing rate{motion.knob (), field.left.rate.dial};
    staple::LabelledKnob tone{field.left.high.dial, "Tone", refined::medium,
                              [this] (double) { return pairReading (&Voice::high); }};
    staple::ParameterRing lowCut{tone.knob (), field.left.low.dial};
    Component mixedStyles;
    staple::TextChip tightChoice{"Tight", staple::TextChip::Look::plain}, rackChoice{"Rack", staple::TextChip::Look::plain},
        chorusChoice{"Chorus", staple::TextChip::Look::plain};
    std::array<staple::TextChip *, 3> choices{&tightChoice, &rackChoice, &chorusChoice};
    void showDetail (staple::Knob &knob, ValueKey face, ValueKey ring)
    {
        field.detail = field.selected != Pair ? nullptr : knob.isRingLit () ? ring : knob.isLit () ? face : nullptr;
        repaint ();
    }
    staple::SegmentedSwitch targets{"Edit voice", {"L+R", "Left", "Center", "Right"}, [this] (int t) { select (t); }};
    SingleStrip leftStrip{*this, field.left, field}, centerStrip{*this, field.center, field},
        rightStrip{*this, field.right, field};
    std::array<SingleStrip *, 3> singles{&leftStrip, &centerStrip, &rightStrip};

    std::vector<std::unique_ptr<ParameterAttachment>> watches;
    Panel (WideProcessor &proc, Session &s) : p (proc), session (s)
    {
        for (Component *c :
             std::initializer_list<Component *>{&field, &strip, &targets, &meter, &out, &styles, &mono, &soloButton, &width,
                                                &pairPitch, &timing, &spread, &motion, &rate, &tone, &lowCut})
            addAndMakeVisible (c);
        configureDelay (timing, field);
        configureMotion (motion, rate);
        spread.setStyle (staple::ParameterRing::Style::hairline);
        spread.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        spread.setArrowSteps (.5, .1);
        spread.textFromValueFunction = directionalSpread;
        spread.spokenValue = directionalSpread;
        spread.parseTypedValue = parseSpread;
        staple::setHelp (spread, "Half the time gap. Positive delays L, negative delays R. Type R 6.5 ms or L 3 ms.",
                         "Spread");
        staple::setHelp (timing.knob (), timing.hintText (), "Delay");
        motion.knob ().onLitChange = [this] { showDetail (motion.knob (), &Voice::motion, &Voice::rate); };
        rate.spokenValue = [this] (double) { return pairReading (&Voice::rate); };
        rate.setTitle ("Rate");
        staple::setHelp (rate, "Turn the outer ring to set the modulation speed in Hz. Shift-drag for fine changes.",
                         "Rate");
        staple::setHelp (motion.knob (), motion.hintText (), "Motion");
        reverbControls::configureTone (tone, lowCut);
        lowCut.setTitle ("Low Cut");
        lowCut.spokenValue = [this] (double hz) {
            return mixed (&Voice::low) ? String ("Mixed") : lowCut.textFromValueFunction (hz);
        };
        lowCut.parseTypedValue = [parse = lowCut.parseTypedValue] (const String &s) -> std::optional<double> {
            if (s.trim ().equalsIgnoreCase ("Off"))
                return 20.;
            return parse (s);
        };
        tone.knob ().onLitChange = [this] { showDetail (tone.knob (), &Voice::high, &Voice::low); };
        tone.knob ().setTitle ("High Cut");
        tone.setHint ("Turn the face to roll off highs on the doubles. Fully right turns High Cut off.");
        staple::setHelp (tone.knob (), tone.hintText (), "High Cut");
        staple::setHelp (lowCut, "Turn the ring to remove bass from the doubles. Fully left turns Low Cut off.", "Low Cut");
        width.setLook (Look::refined);
        connectWidth ();
        width.knob ().setTitle ("Width");
        width.setFaceCaption ("L+R");
        staple::setHelp (width.knob (), "Set the stereo width of Left and Right. At zero, they meet in the center.",
                         "Width");
        configurePitch (pairPitch, trim);
        auto &dial = pairPitch.knob ();
        dial.setTitle ("L+R Pitch");
        trim.setTitle ("L+R Level");
        staple::setHelp (trim, "Set both levels in dB. The first step starts from Left.", "L+R Level");

        trim.spokenValue = [this] (double n) {
            const float l = field.left.value ("level"), r = field.right.value ("level");
            if (l != r)
                return String ("Mixed");
            return levelText (n);
        };
        dial.setPowerToggle ([this] { return pairOn (); }, [this] (bool on) { setPairPower (on); }, "L+R");
        dial.activateOnChange = [this] {
            if (!pairOn ())
                setPairPower (true);
        };
        trim.setEnabled (pairOn ());
        dial.spokenValue = [this] (double) { return differentPitches () ? pairText () : pairPitch.valueText (); };
        dial.onLitChange = [this] {
            field.pitchReadout = field.selected == Pair && pairPitch.knob ().isLit ();
            field.levelReadout = field.selected == Pair && pairPitch.knob ().isRingLit ();
            field.repaint ();
        };
        matchOnEdit (dial, pitchEdit, field.right.param ("st"));
        matchOnEdit (trim, levelEdit, field.right.param ("level"));

        matchOnEdit (motion.knob (), motionEdit, field.right.motion.dial);
        matchOnEdit (rate, rateEdit, field.right.rate.dial);
        matchOnEdit (tone.knob (), highEdit, field.right.high.dial);
        matchOnEdit (lowCut, lowEdit, field.right.low.dial);
        styles.setNavigation (false);
        styles.setRefined (true);
        field.select = [this] (int t) { select (t); };
        addChildComponent (mixedStyles);
        for (int i = 0; i < 3; ++i)
        {
            mixedStyles.addAndMakeVisible (*choices[i]);
            choices[i]->onClick = [this, i] { choose (i); };
            staple::setHelp (*choices[i], "Left and Right have different styles. Choose a style for both.", "Style");
        }
        targets.setRefined (true);
        for (int t = 0; t <= 3; t++)
            staple::setHelp (targets.segment (t),
                             t == Pair ? "Edit both doubles. Pitch and Level match both sides when turned."
                                       : "Edit only the " + StringArray{"", "left", "center", "right"}[t] +
                                             " voice. Width always controls the doubles.",
                             tag (t));
        for (auto *item : p.getParameters ())
        {
            auto &a = *dynamic_cast<RangedAudioParameter *> (item);
            auto k = a.getParameterID ();
            if (k.startsWith ("left_") || k.startsWith ("right_") || k.startsWith ("center_") || k.startsWith ("pair_") ||
                StringArray{"width", "detune", "center_st", "center_level", "pair_style", "mix", "global_bypass", "delay_ms",
                            "motion", "center_power", "motion_rate", "timing_spread"}
                    .contains (k))
                watches.push_back (std::make_unique<ParameterAttachment> (a, [this] (float) {
                    trim.setEnabled (pairOn ());
                    pairPitch.repaint ();
                    width.repaint ();
                    updateStyles ();
                    updateSolo ();
                    field.repaint ();
                }));
        }
        const auto toneGlyph = tone.knob ().getGlyph ();
        for (auto *a : {&field.left, &field.right})
            for (auto *k : {&a->motion, &a->rate, &a->low, &a->high})
                watches.push_back (std::make_unique<ParameterAttachment> (k->dial, [this, toneGlyph] (float) {
                    if (mixed (&Voice::high))
                        tone.knob ().setNumericFace ([] (double) { return String ("Mixed"); });
                    else
                    {
                        tone.knob ().paintFaceContent = nullptr;
                        tone.knob ().setGlyph (toneGlyph);
                    }
                    tone.repaint ();
                    motion.repaint ();
                    field.repaint ();
                }));
        select (Pair);
        soloButton.onStateChange = [this] { updateSolo (); };
        staple::setHelp (soloButton, "Hold Solo or hold S while editing. Release to return to the blend.", "Solo");
        mono.onStateChange = [this] {
            field.mono = mono.isDown ();
            p.monitorMono.store (field.mono);
            field.repaint ();
        };
        staple::setHelp (mono, "Hold to check what survives in mono.", "Mono");
        const StringArray tips{"Close doubles for a clear attack.", "Two offset voices with gentle drift.",
                               "A broader sweep with stronger pitch movement."};
        for (int i = 0; i < 3; i++)
            staple::setHelp (styles.segment (i), tips[i], "Style");
    }
    bool canSolo () const
    {
        const bool on = field.selected == Pair    ? (field.left.on () || field.right.on ())
                        : field.selected == Left  ? field.left.on ()
                        : field.selected == Right ? field.right.on ()
                                                  : field.center.on ();
        return on && field.v ("mix") > 0 && field.v ("global_bypass") < .5f;
    }
    void updateSolo ()
    {
        const bool enabled = canSolo ();
        soloButton.setEnabled (enabled);
        if (!enabled)
            keyHeld = false;
        const bool active = enabled && (keyHeld || soloButton.isDown ());
        if (active == field.solo)
            return;
        field.solo = active;
        p.soloTarget.store (active ? field.selected : -1);
        soloButton.setInk (active ? std::optional<Colour> (accent) : std::nullopt);
        soloButton.setToggleState (active, dontSendNotification);
        field.repaint ();
    }
    void holdSolo ()
    {
        keyHeld = true;
        updateSolo ();
    }
    void releaseSolo ()
    {
        keyHeld = false;
        if (soloButton.isDown ())
            soloButton.setState (Button::buttonNormal);
        updateSolo ();
    }
    void releaseMonitors ()
    {
        releaseSolo ();
        if (mono.isDown ())
            mono.setState (Button::buttonNormal);
    }
    ~Panel () override
    {
        field.finish ();
        if (auto *sat = width.satellite ())
            sat->cancelUserEdit ();
        for (KeyboardSlider *k :
             std::initializer_list<KeyboardSlider *>{&width.knob (), &motion.knob (), &tone.knob (), &rate, &lowCut})
        {
            k->cancelUserEdit ();
            k->onDragStart = nullptr;
            k->onValueChange = nullptr;
            k->onDragEnd = nullptr;
        }
        pairPitch.knob ().cancelUserEdit ();
        trim.cancelUserEdit ();
        trim.onDragStart = nullptr;
        trim.onDragEnd = nullptr;
        trim.onValueChange = nullptr;
        pairPitch.knob ().onDragStart = nullptr;
        pairPitch.knob ().onDragEnd = nullptr;
        pairPitch.knob ().onValueChange = nullptr;
    }
    void select (int t)
    {
        field.closeEntry ();
        if (t != field.selected)
            releaseSolo ();
        if (field.selected == Pair && t != Pair)
            pairPitch.knob ().cancelUserEdit ();
        field.detail = nullptr;
        field.pitchReadout = field.levelReadout = false;
        field.selected = t;
        updateSolo ();
        field.timingReadout = false;
        targets.setChosen (t);
        for (auto *c : std::initializer_list<Component *>{&pairPitch, &timing, &spread, &motion, &rate, &tone, &lowCut})
            c->setVisible (t == Pair);
        for (auto *single : singles)
            single->show (single->v.t == t);
        if (t == Pair)
        {
            width.setSatellite (
                field.left.fine.dial, "Detune",
                [this] (double n) {
                    if (field.left.fine.dial.get () != -field.right.fine.dial.get ())
                        return String ("Mixed");
                    return String::charToString (n < 0 ? 0x2213 : 0xb1) + String (roundToInt (std::abs (n))) + " ct";
                },
                "Set equal and opposite cents, starting from Left. Hover for both voices.");
            auto &fine = *width.satellite ();
            fine.setTitle ("Detune");
            fine.setArrowSteps (1, 1);
            staple::useUnitEntry (fine, "ct");
            fine.onLitChange = [this] {
                field.detail = width.satellite ()->isLit () ? &Voice::fine : nullptr;
                field.repaint ();
                width.repaint ();
            };
            matchOnEdit (fine, detuneEdit, field.right.fine.dial, -1.f);
        }
        else
            width.setSatellite (field.voice (t).fine.dial, tag (t) + " Detune", centsText,
                                "Adjust fine pitch on " + tag (t) + " only.");
        updateStyles ();
        resized ();
        repaint ();
    }
    void updateStyles ()
    {
        int l = roundToInt (field.left.value ("style")), r = roundToInt (field.right.value ("style"));
        int index = field.selected == Pair ? (l == r ? l : -1) : roundToInt (field.voice (field.selected).value ("style"));
        if (index >= 0)
            styles.setChosen (index);
        styles.setVisible (index >= 0);
        mixedStyles.setVisible (index < 0);
    }
    void choose (int i)
    {
        auto change = [&] (String id, float x) {
            auto &a = p.parameter (id);
            return NewValue{&a, a.convertTo0to1 (x)};
        };
        std::vector<NewValue> changes;
        constexpr float settings[][3] = {{4, 11, 8}, {defaultCents, defaultDelay, defaultMotion}, {6, 18, 62}};
        if (field.selected == Pair)
        {
            int old = roundToInt (field.v ("pair_style"));
            if (i == old && field.left.value ("style") == i && field.right.value ("style") == i)
                return;
            for (auto id : {"pair_style", "left_style", "right_style"})
                changes.push_back (change (id, i));
            int j = 0;
            for (auto id : {"detune", "delay_ms", "motion"})
            {
                changes.push_back (change (id, field.v (id) + settings[i][j] - settings[old][j]));
                ++j;
            }
        }
        else
        {
            auto &a = field.voice (field.selected);
            int old = roundToInt (a.value ("style"));
            if (old == i)
                return;
            changes.push_back (change (vid (a.t, "style"), i));
            const auto motion = jlimit (0.f, 100.f, a.motion.dial.get () + settings[i][2] - settings[old][2]);
            changes.push_back (change (vid (a.t, "motion"), motion - (a.t == Center ? 0 : field.v ("motion"))));
        }
        session.editHistory ().setAsOneEdit (changes);
    }
    void paintOverChildren (Graphics &g) override
    {
        if (!mixedStyles.isVisible ())
            return;
        auto area = styles.getBounds ();
        area.setX (styles.getRight () + layout::gap);
        area.setRight (targets.getX ());
        const auto dot = refined::ringDot;
        g.setColour (accent);
        g.fillEllipse (Rectangle<float> (dot, dot).withCentre ({float (area.getX ()), float (area.getCentreY ())}));
        g.setFont (staple::labelFont ());
        g.drawText ("Mixed", area.withTrimmedLeft (roundToInt (dot) + layout::menuPadding), Justification::centredLeft);
    }
    void resized () override
    {
        const auto area = getLocalBounds ();
        const auto centre = area.getCentreX ();
        const auto diameter = width.knob ().getDiameter ();
        const auto bounds = reverbControls::stripBounds (area, tone, diameter);
        strip.setBounds (bounds);
        strip.setBulge (centre, diameter);
        auto display = area.withBottom (bounds.getY ());
        auto toolbar = display.removeFromTop (staple::SegmentedSwitch::height);
        field.setBounds (display.withTrimmedTop (layout::gap));
        out.place (meter, area.withBottom (display.getBottom () - layout::gap).removeFromRight (layout::meterWidth));
        toolbar.reduce (layout::outerPadding, 0);
        styles.setBounds (toolbar.removeFromLeft (styles.idealWidth ()));
        mixedStyles.setBounds (styles.getBounds ());
        for (int i = 0; i < 3; ++i)
            choices[i]->setBounds (styles.segment (i).getBounds ());
        targets.setBounds (toolbar.withSizeKeepingCentre (targets.idealWidth (), toolbar.getHeight ())
                               .withCentre ({centre, toolbar.getCentreY ()}));
        toolbar.removeFromRight (layout::meterWidth + layout::gap);
        const auto chipWidth = std::max (mono.getIdealWidth (), soloButton.getIdealWidth ());
        for (auto *chip : {&mono, &soloButton})
        {
            chip->setBounds (toolbar.removeFromRight (chipWidth));
            toolbar.removeFromRight (layout::gap);
        }

        // Share each column across all four edit targets. The common Width wheel
        // and its L+R caption never follow the current selection.
        const int line = bounds.getBottom () - layout::gap - staple::LabelledKnob::labelHeight;
        const int column = std::max ({tone.knob ().getIdealSize (), pairPitch.idealWidth (), tokens::strip::smallPitch});
        const int mainColumn = width.idealWidth ();
        const auto positions =
            staple::spreadEvenly (area.getWidth (), {column, column, mainColumn, column, column}, layout::groupGap);
        const auto wheel = [line] (staple::Wheel &k, int x) {
            k.setSize (k.idealWidth (), k.idealHeight ());
            k.setTopLeftPosition (x - roundToInt (k.faceCentre ().x), line - k.labelTop ());
        };
        wheel (width, centre);
        // A single Delay has no Spread ring. Anchor the face centre and the caption
        // independently so the different ring margins never move the knob.
        const auto faceY = line - staple::LabelledKnob::gap - tone.knob ().getIdealSize () / 2;
        const auto place = [&] (staple::LabelledKnob &k, int index, staple::ParameterRing *ring) {
            k.alignInColumn ({positions[index], 0, column, 0}, faceY, line);
            if (ring)
                ring->setBounds (k.knob ().getBounds () + k.getPosition ());
        };
        const auto row = [&] (auto &filter, auto &low, auto &delay, staple::ParameterRing *offset, auto &depth, auto &speed,
                              auto &pitch) {
            place (filter, 0, &low);
            place (delay, 1, offset);
            place (depth, 3, &speed);
            wheel (pitch, positions.back () + column / 2);
        };
        row (tone, lowCut, timing, &spread, motion, rate, pairPitch);
        for (auto *single : singles)
            row (single->tone, single->low, single->time, nullptr, single->depth, single->speed, single->pitch);
    }
};

struct Editor final : EditorShell, KeyListener
{
    Panel panel;
    PluginFooter bottom;

    Editor (WideProcessor &p, Session &s, String title)
        : EditorShell (p, s, {title, "global_bypass"}), panel (p, s),
          bottom (p, p.parameterState (), s,
                  PluginFooter::Config::standardOutput (p.parameterState (), "global_bypass",
                                                        {OutputParameterIds::withoutAutoGain ()}))
    {
        auto &look = stapleLookAndFeel ();
        look.setColour (staple::LookAndFeel::accentId, accent);
        look.setColour (staple::LookAndFeel::inkId, ivory);
        look.setColour (staple::LookAndFeel::fillId, palette.fill);
        // Input Pan always uses stereo L/R, even if Output is in M/S mode.
        panel.field.parsePan = bottom.inputPopover ().inputPanRing ()->parseTypedValue;
        p.onPreset = [this] (int t) {
            panel.field.finish ();
            panel.field.clearHover ();
            panel.releaseMonitors ();
            panel.select (t);
        };
        open (panel, bottom);
        addKeyListener (this);
    }
    void focusOfChildComponentChanged (FocusChangeType cause) override
    {
        EditorShell::focusOfChildComponentChanged (cause);
        if (!hasKeyboardFocus (true))
            panel.releaseMonitors ();
    }
    void focusLost (FocusChangeType cause) override
    {
        EditorShell::focusLost (cause);
        if (!hasKeyboardFocus (true))
            panel.releaseMonitors ();
    }
    ~Editor () override
    {
        panel.p.onPreset = {};
        panel.p.monitorMono.store (false);
        panel.p.soloTarget.store (-1);
        removeKeyListener (this);
    }
    bool keyPressed (const KeyPress &key, Component *origin) override
    {
        if (key.getKeyCode () != 'S' || key.getModifiers ().isAnyModifierKeyDown () ||
            header ().presetBrowser ().isVisible () || dynamic_cast<TextEditor *> (origin) || !panel.canSolo ())
            return false;
        panel.holdSolo ();
        return true;
    }
    bool keyStateChanged (bool, Component *) override
    {
        if (panel.keyHeld && !KeyPress::isKeyCurrentlyDown ('S'))
        {
            panel.releaseSolo ();
            return true;
        }
        return false;
    }
};

AudioProcessorEditor *WideProcessor::createEditor ()
{
    return new Editor (*this, session, getName ());
}
