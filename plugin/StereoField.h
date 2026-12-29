#pragma once

#include "NodeReadout.h"
struct Field final : Component, private EditorTick::Client
{
    WideProcessor &p;
    wide::Meters &meters{p.meters};
    wide::Settings sound () const { return p.sound (); }
    bool capture = false, mono = false;
    bool timingReadout = false, pitchReadout = false, levelReadout = false, solo = false;
    VoiceValue Voice::*detail = nullptr;
    bool heard (int t) const { return !solo || focused (t); }
    Voice left{p, Left}, center{p, Center}, right{p, Right};
    Voice &voice (int t) { return t == Left ? left : t == Right ? right : center; }
    const Voice &sideVoice (float side) const { return side < 0 ? left : right; }
    int selected = Pair;
    std::function<void (int)> select;
    // Store pan as the displacement from the Width knob's symmetric positions.
    float pan (const Voice &a) const { return voicePan (a.t, a.value ("pan"), v ("width")); }
    String panText (const Voice &a) const { return outputPanText (pan (a), false); }
    Point<float> centerPoint () const
    {
        return {mid () + (mono ? 0.f : pan (center) * span () / maxWidth),
                getHeight () * .607f - (center.value ("level") + 16) * 1.1f};
    }
    bool focused (int t) const { return selected == t || (selected == Pair && t != Center); }
    using Pt = Point<float>;
    Field (WideProcessor &a) : EditorTick::Client (static_cast<Component &> (*this)), p (a)
    {
        setTitle ("Stereo field");
        staple::setHelp (*this,
                         "Double-click a value to type. Drag across for Pan or Width, up for Level. Option shows Delay. "
                         "Power stays on Pitch.",
                         "Field");
    }
    float v (const char *k) const { return readParam (p, k); }
    static bool belowFloor (const Voice &a)
    {
        return a.time.dial.get () < wide::Settings::nominalMinimumMs &&
               wide::Settings::shifting (a.value ("st"), a.fine.dial.get (), a.motion.dial.get ());
    }
    static String delayCaption (const Voice &a)
    {
        return belowFloor (a) ? "Min " + timeLabel (wide::Settings::nominalMinimumMs) : "Delay";
    }
    float arrival (float s) const { return sideVoice (s).time.dial.get (); }
    bool unisonActive () const { return center.on () && center.value ("st") == 0 && center.fine.dial.get () == 0; }
    float mid () const { return getWidth () * .5f; }
    float span () const { return mid () * .79f; }
    float fraction () const { return mono || v ("global_bypass") > .5f || v ("mix") == 0 ? 0.f : v ("width") / maxWidth; }
    static constexpr float hMargin () { return handles::selectedDiameter + layout::gap; }
    Pt point (float side) const
    {
        const auto &a = sideVoice (side);
        const auto f = pan (a) / maxWidth;
        float x = mid () + f * span ();
        float y = getHeight () * (.24f + .31f * f * f) - (a.value ("level") + 12) * 1.45f;
        // Keep coincident handles within reach, including the dry marker at zero width.
        const float clearance = handles::selectedDiameter + handles::selectedRing;
        if (std::abs (x - mid ()) < handles::selectedDiameter)
        {
            x = mid () + side * handles::selectedDiameter;
            y = jmax (y, hMargin ());
        }
        if (std::abs (pan (left) - pan (right)) * span () / maxWidth < clearance &&
            std::abs (x - mid ()) > handles::selectedDiameter)
            x += side * clearance / 2;
        if (centerPoint ().getDistanceFrom ({x, y}) < clearance)
            y = centerPoint ().y - clearance;
        return {x, jlimit (handles::selectedDiameter, getHeight () - hMargin (), y)};
    }
    // Modulate the trail, leaving endpoints and all parameter values fixed.
    double phase = 0, rightPhase = 0, centerPhase = 0, elapsed = 0;
    float light[2]{.5f, .5f};

    bool moving () const
    {
        return !mono && v ("mix") > 0 && !v ("global_bypass") &&
               ((fraction () > 0 &&
                 ((left.on () && left.motion.dial.get () > 0) || (right.on () && right.motion.dial.get () > 0))) ||
                (center.on () && center.motion.dial.get () > 0));
    }
    bool isActive () const override { return isShowing () && moving (); }
    float bend (float side) const
    {
        const auto shape = roundToInt (sideVoice (side).value ("style"));
        const double phase = side < 0 ? this->phase : rightPhase;
        const double lfo = wide::drift (shape, phase, side < 0 ? -1 : 1);
        return float (lfo) * sideVoice (side).motion.dial.get () * .34f * jmin (1.f, fraction () * 3);
    }
    void advance (double seconds)
    {
        if (!moving ())
            return;
        // Integrating frequency preserves the current phase while the rate ring moves.
        phase += seconds * MathConstants<double>::twoPi * left.rate.dial.get ();
        rightPhase += seconds * MathConstants<double>::twoPi * right.rate.dial.get ();
        centerPhase += seconds * MathConstants<double>::twoPi * center.rate.dial.get ();
        for (int ch = 0; ch < 2; ++ch)
        {
            const float energy = jlimit (0.f, 1.f, float ((meters.rms[ch] + 22) / 16));
            light[ch] += (energy - light[ch]) * float (1 - std::exp (-seconds * 10));
        }
    }
    void tick (double seconds) override
    {
        if (!isShowing ())
            return;
        if (!capture)
            advance (seconds);
        elapsed += seconds;
        if (moving () && elapsed >= .030)
        {
            elapsed = 0;
            repaint ();
        }
    }
    // Mouse-down locks the edit for the gesture. While hovering, Option is
    // momentary, including when the pointer stays still and Motion is off.
    bool optionHeld = false;
    using Part = NodeReadout::Part;
    std::unique_ptr<TextEditor> entry;
    std::optional<NodeReadout> editing;
    String rejected;
    std::function<std::optional<double> (const String &)> parsePan;
    bool showingDelay () const { return editing ? editing->part == Part::delay : drag != 0 ? delayMode : optionHeld; }
    bool showsNode (float id) const
    {
        const float node = editing ? editing->node : drag != 0 ? drag : hover;
        if (node == 0)
            return false;
        if (node == id)
            return true;
        if (node == 2 || id == 2)
            return false;
        return drag != 0 ? linked && (changed || delayMode) : selected == Pair && showingDelay ();
    }
    static int targetFor (float id) { return id == 2 ? Center : id < 0 ? Left : Right; }
    Pt nodePoint (float id) const { return id == 2 ? centerPoint () : point (id); }
    float columnFor (float id) const
    {
        auto x = nodePoint (id).x;
        if (id == 2)
            return x;
        const float direction = std::abs (point (-id).x - x) < layout::sideColumn ? id : x < mid () ? -1.f : 1.f;
        return mid () + direction * std::max (float (tokens::strip::smallPitch), std::abs (x - mid ()));
    }
    // The same measured rectangles drive painting, hit testing and text entry.
    template <typename Visitor> void cards (Visitor visit)
    {
        if (mono || v ("global_bypass") > .5f || v ("mix") == 0 || detail || pitchReadout || timingReadout || levelReadout)
            return;
        namespace card = staple::readoutCard;
        for (float id : {-1.f, 1.f, 2.f})
        {
            if (!showsNode (id) || !heard (targetFor (id)))
                continue;
            const auto &a = voice (targetFor (id));
            const auto name = tag (a.t) + (a.on () ? " " : " OFF ");
            const auto span = layout::controlColumn;
            const bool delay = showingDelay ();
            const int w = delay ? std::max (span, roundToInt (staple::readoutCardWidth (name + delayCaption (a),
                                                                                        timeLabel (a.time.dial.get ()))))
                                : span;
            const int gap = layout::menuPadding;
            const int total = delay ? w : w * 2 + gap;
            const auto anchor = nodePoint (id);
            const int clearance = roundToInt (handles::selectedDiameter * handles::hoverScale / 2) + gap;
            int top = roundToInt (anchor.y) + (id == 2 ? clearance : -card::height - clearance);
            if (top < 0)
                top = roundToInt (anchor.y) + clearance;
            if (top + card::height > getHeight ())
                top = roundToInt (anchor.y) - clearance - card::height;
            auto box = Rectangle<int> (roundToInt (columnFor (id)) - total / 2, top, total, card::height)
                           .constrainedWithin (getLocalBounds ().withTrimmedRight (layout::meterWidth));
            if (delay)
                visit (NodeReadout{id, Part::delay, name + delayCaption (a), timeLabel (a.time.dial.get ()), box});
            else
            {
                visit (NodeReadout{id, Part::pan, name + "Pan", panText (a), box.removeFromLeft (w)});
                visit (
                    NodeReadout{id, Part::level, name + "Level", levelText (a.value ("level")), box.withTrimmedLeft (gap)});
            }
        }
    }
    std::optional<NodeReadout> cardAt (Pt pos)
    {
        std::optional<NodeReadout> result;
        cards ([&] (const NodeReadout &c) {
            if (c.bounds.toFloat ().contains (pos))
                result = c;
        });
        return result;
    }
    bool onWay (Pt pos)
    {
        bool keep = false;
        cards ([&] (const NodeReadout &c) {
            const auto anchor = nodePoint (c.node);
            // The ray from the handle through the pointer must still reach
            // a card. This also covers off-axis cards when Width is narrow.
            const auto box = c.bounds.toFloat ().expanded (layout::menuPadding * .5f);
            const auto path = Line<float> (anchor, pos).withLengthenedEnd (float (getWidth ()));
            keep |= box.intersects (Line<float> (pos, path.getEnd ()));
        });
        return keep;
    }
    void closeEntry ()
    {
        if (!entry)
            return;
        editing.reset ();
        rejected.clear ();
        staple::closeTypeInField (entry);
        clearHover ();
    }
    void commitEntry ()
    {
        if (!editing || !entry)
            return;
        const auto c = *editing;
        auto text = entry->getText ().trim ();
        if (text.isEmpty () || text == c.value)
        {
            closeEntry ();
            return;
        }
        const auto parsed =
            c.part == Part::pan ? parsePan (text) : staple::parseValue (text, c.part == Part::delay ? "ms" : "dB");
        if (!parsed || !std::isfinite (*parsed) || (c.part == Part::delay && *parsed < 0))
        {
            rejected = text;
            entry->selectAll ();
            repaint ();
            return;
        }
        closeEntry ();
        beginNode (c.node, c.part == Part::delay);
        auto &a = voice (hitVoice ());
        switch (c.part)
        {
        case Part::pan:
            setPan (a, float (*parsed));
            break;
        case Part::level:
            setLevel (a, float (*parsed));
            break;
        case Part::delay:
            setDelay (a, startDelay + float (*parsed) - a.time.dial.get ());
            break;
        }
        finish ();
    }
    void beginEntry (const NodeReadout &c)
    {
        if (entry || drag)
            return;
        editing = c;
        entry = staple::makeTypeInField (c.title + " value", c.value, [this] { commitEntry (); }, [this] { closeEntry (); });
        entry->setAccessible (true);
        addAndMakeVisible (*entry);
        entry->setBounds (c.editorBounds ());
        staple::focusTypeInField (*entry);
        repaint ();
    }
    void paint (Graphics &g) override
    {
        const float h = getHeight (), cx = mid (), base = h * .997f;
        const auto nameFont = staple::capsLabelFont ();
        const auto valueFont = staple::readoutValueFont ();
        const auto labelOffset = handles::selectedDiameter / 2 + layout::gap + valueFont.getHeight () / 2;
        // Use the same typeface and metrics for text measurement and drawing.
        const auto label = [&] (const String &text, float x, float y, Colour ink, const Font &font, bool card = false) {
            const auto pad = card ? layout::menuPadding : 0;
            const int w = staple::textWidth (font, text) + 2 * pad;
            const int height = roundToInt (std::ceil (font.getHeight ())) + 2 * pad;
            const auto box = Rectangle<int> (w, height)
                                 .withCentre ({roundToInt (x), roundToInt (y)})
                                 .constrainedWithin (getLocalBounds ().withTrimmedRight (layout::meterWidth));
            if (card)
            {
                g.setColour (colours::menu);
                g.fillRoundedRectangle (box.toFloat (), tokens::size::r1);
            }
            g.setFont (font);
            g.setColour (ink);
            g.drawText (text, box, Justification::centred, false);
        };
        const auto voiceLabel = [&] (const Voice &a, Pt at, float direction, Colour ink) {
            const auto text = tag (a.t) + (a.on () ? "" : "  OFF");
            const auto half = staple::textWidth (nameFont, text) * .5f;
            const auto offset = handles::selectedDiameter * .5f + layout::menuPadding + half;
            if (at.x + offset + half > getWidth () - layout::meterWidth)
                direction = -1;
            label (text, at.x + direction * offset, at.y, ink, nameFont);
        };
        auto arc = [&] (float x, float k) {
            return Pt{cx + x * span () * k, base - (base - h * (.24f + .31f * x * x)) * k};
        };
        auto origin = Pt{cx, base};
        for (int i = 1; i <= 4; ++i)
        {
            Path path;
            path.startNewSubPath (arc (-1, i * .25f));
            for (int t = -99; t <= 100; ++t)
                path.lineTo (arc (t * .01f, i * .25f));
            g.setColour (accent.withAlpha (i == 4 ? .21f : .075f));
            g.strokePath (path, PathStrokeType (1.f));
        }
        for (int t = -30; t <= 30; ++t)
        {
            float f = t / 30.f;
            g.setColour (accent.withAlpha (t % 5 == 0 ? .32f : .15f));
            g.drawLine ({arc (f, 1.01f), arc (f, t % 5 == 0 ? 1.046f : 1.026f)}, 1);
            if (t % 5 == 0)
            {
                g.setColour (accent.withAlpha (.065f));
                g.drawLine ({origin, arc (f, 1)}, 1);
            }
        }
        const auto disc = [&] (Pt at, Colour colour, bool selected, bool over, bool on) {
            const auto diameter =
                (selected ? handles::selectedDiameter : handles::diameter) * (over ? handles::hoverScale : 1.f);
            const auto ring = selected ? handles::selectedRing : handles::ring;
            const auto box = Rectangle<float> (diameter, diameter).withCentre (at);
            if (on)
            {
                const auto glow = box.expanded (handles::glow);
                g.setGradientFill (
                    ColourGradient (colour.withMultipliedAlpha (selected ? handles::glowAlpha : handles::sheenAlpha), at,
                                    colour.withAlpha (0.f), glow.getCentre ().translated (0, glow.getHeight () / 2), true));
                g.fillEllipse (glow);
                g.setColour (colour);
                g.fillEllipse (box.reduced (tokens::size::focusOffset + ring));
            }
            g.setColour (colour.withMultipliedAlpha (on ? handles::bypassedAlpha : handles::bypassedRingAlpha));
            g.drawEllipse (box.reduced (ring * .5f), ring);
        };
        const auto nodeColour = [] (bool selected) { return selected ? accent : colours::text2; };
        const bool inspect = detail || pitchReadout || levelReadout || timingReadout;
        auto value = [this] (const Voice &a) -> String {
            if (detail)
            {
                const RangedAudioParameter &d = (a.*detail).dial;
                return d.getText (d.getValue (), 32);
            }
            if (pitchReadout)
                return intervalText (a.value ("st"));
            if (timingReadout)
                return timeLabel (belowFloor (a) ? wide::Settings::nominalMinimumMs : a.time.dial.get ());
            return levelText (a.value ("level"));
        };
        auto bubble = [&] (const Voice &a, float x, float y) {
            const auto txt = tag (a.t) + (a.on () ? "   " : " OFF   ") + value (a);
            label (txt, x, y, a.on () ? ivory : muted, valueFont, true);
        };
        const bool off = v ("global_bypass") > .5f || v ("mix") == 0;
        float mix = off ? 0.f : std::sqrt (v ("mix") / 100);
        if (!mono && !off)
        {
            for (float s : {-1.f, 1.f})
            {
                auto end = point (s);
                const auto &a = sideVoice (s);
                const bool focus = focused (a.t);
                const auto ink = nodeColour (focus);
                const float dir = end.x < cx ? -1.f : 1.f;
                const float x = columnFor (s);
                if (!heard (a.t))
                {
                    disc (end, colours::text3, false, false, false);
                    voiceLabel (a, end, dir, colours::text3);
                    continue;
                }
                const bool underPointer = hover == s || drag == s;
                if (inspect)
                    bubble (a, x, end.y - labelOffset);
                if (!a.on ())
                {
                    disc (end, ink, focus, underPointer, false);
                    if (!inspect && !showsNode (s))
                        voiceLabel (a, end, dir, muted);
                    continue;
                }
                const float amount = a.motion.dial.get () * .01f;
                const float energy = light[s < 0 ? 0 : 1];
                const float drift = (10 + amount * 26) * jmin (1.f, fraction () * 4);
                const float swing = bend (s);
                const float reach = std::abs (end.x - cx);
                // One flowing band per voice. Light follows the measured stereo output.
                const float envelope = (focus ? 1.f : .34f) * (.5f + amount * (energy - .5f));
                const float crest = .53f + .23f * amount * float (std::sin ((s < 0 ? phase : rightPhase) * 1.45 + s));
                for (int j = -12; j <= 12; ++j)
                {
                    const float t = j / 12.f;
                    float bulge = drift * t;
                    Path line;
                    line.startNewSubPath (origin);
                    line.cubicTo (cx + dir * (jmin (35.f, reach * .35f) + bulge * .4f),
                                  base - h * .38f - bulge + swing * .7f, end.x - dir * (jmin (65.f, reach * .5f) + bulge),
                                  end.y + bulge * 1.3f + swing * 1.45f, end.x, end.y);
                    float ink = (.32f - .25f * std::abs (t)) * mix;
                    ColourGradient shade (accent.withAlpha (.025f), origin, accent.withAlpha (ink * .7f), end, false);
                    shade.addColour (crest, accent.withAlpha (ink * (.6f + envelope)));
                    g.setGradientFill (shade);
                    g.strokePath (line, PathStrokeType (1.25f));
                }
                const float halo = 14 + amount * (5 + energy * 15);
                g.setGradientFill (ColourGradient (accent.withAlpha (.04f + envelope * .21f), end, accent.withAlpha (0.f),
                                                   end.translated (halo, 0), true));
                g.fillEllipse (Rectangle<float> (2 * halo, 2 * halo).withCentre (end));
                g.setColour (accent.withAlpha (.44f));
                g.drawLine ({origin, end}, .8f);
                disc (end, ink, focus, underPointer, true);
                if (!inspect && !showsNode (s))
                    voiceLabel (a, end, dir, ink);
            }
        }
        else if (inspect)
        {
            bubble (left, cx - tokens::strip::smallPitch, h * .24f);
            bubble (right, cx + tokens::strip::smallPitch, h * .24f);
        }
        auto dry = arc (0, 1);
        g.setColour (ivory.withAlpha (.56f));
        g.drawLine ({origin, dry}, 1.f);
        disc (dry, ivory, false, false, !solo && (v ("mix") < 100 || off));
        label (solo                 ? "SOLO  " + tag (selected)
               : mono               ? "MONO"
               : off                ? "DRY"
               : v ("mix") == 100   ? "WET"
               : fraction () < .21f ? "CENTER"
                                    : "DRY",
               cx, dry.y - labelOffset, solo ? accent : ivory, nameFont);
        if (!off && heard (Center))
        {
            auto a = centerPoint ();
            bool focus = selected == Center;
            auto colour = nodeColour (focus);
            if (center.on ())
            {
                const float d = center.motion.dial.get () * .14f;
                const int shape = roundToInt (center.value ("style"));
                const double wave = shape == 1 ? .72 * std::sin (centerPhase) + .28 * std::sin (centerPhase * 1.71 + .7)
                                               : (shape == 0 ? .65 : 1.) * std::sin (centerPhase);
                if (d > 0 && !mono)
                {
                    for (int i = -4; i <= 4; i++)
                    {
                        Path line;
                        line.startNewSubPath (origin);
                        line.quadraticTo ((cx + a.x) * .5f + d * (wave + i * .32f), a.y + 30, a.x, a.y);
                        g.setColour (colour.withAlpha (.16f));
                        g.strokePath (line, PathStrokeType (1.f));
                    }
                }
                g.setColour (colour.withAlpha (.55f));
                g.drawLine ({origin, a}, .8f);
            }
            disc (a, colour, focus, hover == 2 || drag == 2, center.on ());
            if (timingReadout && center.on ())
                bubble (center, a.x, a.y + labelOffset);
            else if (!showsNode (2))
                voiceLabel (center, a, 1.f, colour);
        }
        cards ([&] (const NodeReadout &c) {
            const bool typing = editing && editing->node == c.node && editing->part == c.part;
            c.draw (g, *this, typing, typing && rejected.isNotEmpty () && entry->getText ().trim () == rejected);
        });
    }
    float delayLimit = 0, drag = 0, hover = 0, startPan = 0, startLevel = 0, startDelay = 0, otherPan = 0;
    float handle (Pt pt) const
    {
        if (mono || v ("global_bypass") > .5f || v ("mix") == 0)
            return 0;
        float best = handles::selectedDiameter / 2 + handles::hitRadius, id = 0;
        for (float s : {-1.f, 1.f, 2.f})
        {
            if (!heard (s == 2 ? Center : s < 0 ? Left : Right))
                continue;
            const auto d = (s == 2 ? centerPoint () : point (s)).getDistanceFrom (pt);
            if (d < best)
            {
                best = d;
                id = s;
            }
        }
        return id;
    }
    // Match the knob readout grace period while crossing the gap to a card.
    int restChecks = 0;
    staple::TipWatchdog watchdog{[this] (Pt screen) {
        if (entry || drag || capture)
            return;
        const auto pos = getLocalPoint (nullptr, screen);
        if (!staple::TipWatchdog::isPointerOver (*this, screen) ||
            (!handle (pos) && !cardAt (pos) && ++restChecks >= staple::Knob::restOnWayChecks))
            clearHover ();
    }};
    void modifierKeysChanged (const ModifierKeys &mods) override
    {
        optionHeld = mods.isAltDown ();
        if (hover != 0 && !drag)
            repaint ();
        Component::modifierKeysChanged (mods);
    }
    void mouseEnter (const MouseEvent &e) override { mouseMove (e); }
    void mouseMove (const MouseEvent &e) override
    {
        if (entry)
            return;
        restChecks = 0;
        optionHeld = e.mods.isAltDown ();
        const auto card = cardAt (e.position);
        const auto node = handle (e.position);
        if (card)
            hover = card->node;
        else if (node || !hover || !onWay (e.position))
            hover = node;
        if (hover != 0 && !capture)
            watchdog.start ();
        else
            watchdog.stop ();
        setMouseCursor (card   ? MouseCursor::IBeamCursor
                        : node ? MouseCursor::DraggingHandCursor
                               : MouseCursor::NormalCursor);
        repaint ();
    }
    void clearHover ()
    {
        watchdog.stop ();
        optionHeld = false;
        hover = 0;
        repaint ();
    }
    void mouseExit (const MouseEvent &) override
    {
        if (!entry)
            clearHover ();
    }
    bool changed = false, linked = false, delayMode = false, horizontal = false, vertical = false;
    std::vector<RangedAudioParameter *> active;
    int hitVoice () const { return targetFor (drag); }
    void write (RangedAudioParameter &d, float n)
    {
        if (std::find (active.begin (), active.end (), &d) == active.end ())
        {
            d.beginChangeGesture ();
            active.push_back (&d);
        }
        d.setValueNotifyingHost (d.convertTo0to1 (n));
    }
    void finish ()
    {
        closeEntry ();
        for (auto *d : active)
            d->endChangeGesture ();
        active.clear ();
        drag = 0;
        changed = horizontal = vertical = false;
        repaint ();
    }
    ~Field () override { finish (); }
    void mouseDown (const MouseEvent &e) override
    {
        finish ();
        mouseMove (e);
        if (!e.mods.isLeftButtonDown () || e.mods.isPopupMenu () || cardAt (e.position))
            return;
        const auto node = handle (e.position);
        if (node)
            beginNode (node, optionHeld);
    }
    void beginNode (float id, bool delay)
    {
        drag = id;
        auto &a = voice (hitVoice ());
        linked = selected == Pair && drag != 2;
        delayMode = delay;
        startPan = pan (a);
        otherPan = pan (sideVoice (-drag));
        startLevel = a.value ("level");
        startDelay = linked ? v ("delay_ms") : a.time.dial.get ();
        delayLimit = std::abs (v ("timing_spread"));
    }
    void mouseDrag (const MouseEvent &e) override
    {
        if (!drag)
            return;
        const int dx = e.getDistanceFromDragStartX (), dy = e.getDistanceFromDragStartY ();
        // Only open gestures for axes the user has intentionally moved.
        horizontal |= !delayMode && std::abs (dx) >= 4 && std::abs (dx) * 6 >= std::abs (dy);
        vertical |= std::abs (dy) >= 4 && (delayMode || std::abs (dy) * 6 >= std::abs (dx));
        if (!horizontal && !vertical)
            return;
        if (!changed && !linked)
            select (hitVoice ());
        changed = true;
        auto &a = voice (hitVoice ());
        if (horizontal)
            setPan (a, startPan + dx * maxWidth / span ());
        if (vertical && delayMode)
            setDelay (a, startDelay + dy * .2f);
        else if (vertical)
            setLevel (a, startLevel - std::round (dy / 4.f));
        repaint ();
    }
    // Typed values and pointer gestures share targeting, limits and undo.
    void setPan (Voice &a, float value)
    {
        const float x = std::round (jlimit (-maxWidth, maxWidth, value));
        if (drag == 2)
        {
            write (a.param ("pan"), x);
            return;
        }
        const float l = drag < 0 ? x : linked ? -x : otherPan;
        const float r = drag > 0 ? x : linked ? -x : otherPan;
        const float width = std::round (std::abs (r - l) * .5f);
        write (p.parameter ("width"), width);
        write (left.param ("pan"), l + width);
        write (right.param ("pan"), r - width);
    }
    void setDelay (Voice &a, float delay)
    {
        if (linked)
        {
            const float gap = jmin (delayLimit, startDelay, maxDelay - startDelay);
            write (p.parameter ("delay_ms"), jlimit (gap, maxDelay - gap, delay));
        }
        else
            write (a.time.dial, delay);
    }
    void setLevel (Voice &a, float db)
    {
        write (a.param ("level"), db);
        if (linked)
            write (voice (drag < 0 ? Right : Left).param ("level"), db);
    }
    void mouseUp (const MouseEvent &e) override
    {
        if (drag && !changed && e.getNumberOfClicks () == 1)
            select (hitVoice ());
        finish ();
        if (getLocalBounds ().toFloat ().contains (e.position))
            mouseMove (e);
        else
            clearHover ();
    }
    void mouseDoubleClick (const MouseEvent &e) override
    {
        if (e.mods.isPopupMenu () || e.mods.isMiddleButtonDown ())
            return;
        if (const auto card = cardAt (e.position))
            return beginEntry (*card);
        const auto id = handle (e.position);
        if (!id)
            return;
        if (id == 2)
        {
            select (Center);
            auto &d = center.param ("pan");
            setTogether ({{&d, d.getDefaultValue ()}});
        }
        else
        {
            auto &w = p.parameter ("width"), &l = left.param ("pan"), &r = right.param ("pan");
            setTogether ({{&w, w.getDefaultValue ()}, {&l, l.getDefaultValue ()}, {&r, r.getDefaultValue ()}});
            select (Pair);
        }
    }
};
