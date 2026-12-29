// Pair and single controls use the same Staple setup and placement. Only the
// attachment, help text and the linked Mixed readout depend on selection.
static void configurePitch (staple::Wheel &pitch, staple::ParameterRing &level)
{
    pitch.setLook (Look::refined);
    pitch.knob ().setArrowSteps (1, 1);
    staple::useSemitoneEntry (pitch.knob ());
    level.setStyle (staple::ParameterRing::Style::hairline);
    level.setArrowSteps (1, 1);
    pitch.addRing (level);
}
static void configureMotion (staple::LabelledKnob &depth, staple::ParameterRing &speed)
{
    depth.setLook (Look::refined);
    depth.knob ().setNumericFace ([&depth] (double) { return depth.valueText (); });
    staple::useUnitEntry (depth.knob (), "%");
    speed.setStyle (staple::ParameterRing::Style::hairline);
    speed.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    speed.setArrowSteps (.05, .01);
    speed.textFromValueFunction = rateText;
    speed.spokenValue = rateText;
}
static void configureDelay (staple::LabelledKnob &time, Field &field)
{
    time.setLook (Look::refined);
    time.knob ().setNumericFace (timeLabel);
    time.knob ().onLitChange = [&time, &field] {
        if (time.isVisible ())
        {
            field.timingReadout = time.knob ().isLit () || time.knob ().isRingLit ();
            time.repaint ();
            field.repaint ();
        }
    };
}
struct SingleStrip
{
    Voice &v;
    Field &field;
    staple::LabelledKnob tone{v.high.dial, "Tone", refined::medium,
                              [] (double n) { return n >= 20000 ? String ("Off") : valueText::frequency (n); }};
    staple::ParameterRing low{tone.knob (), v.low.dial};
    staple::LabelledKnob time{v.time.dial, "Delay", refined::medium, timeLabel};
    staple::LabelledKnob depth{v.motion.dial, "Motion", refined::medium, valueText::percent};
    staple::ParameterRing speed{depth.knob (), v.rate.dial};
    staple::Wheel pitch{v.param ("st"), "Pitch", refined::medium, intervalText,
                        "Adjust this voice in semitones. Click its power symbol to mute it."};
    staple::ParameterRing level{pitch.knob (), v.param ("level")};
    std::unique_ptr<staple::PowerToggleAttachment> power;
    std::unique_ptr<ParameterAttachment> on;
    std::array<Component *, 7> parts{&tone, &low, &time, &depth, &speed, &pitch, &level};
    SingleStrip (Component &panel, Voice &voice, Field &f) : v (voice), field (f)
    {
        for (auto *k : parts)
            if (k != &level)
                panel.addChildComponent (k);
        reverbControls::configureTone (tone, low);
        tone.setHint ("Turn the face to roll off highs on this voice. The outer ring cuts bass.");
        tone.knob ().setTitle (tag (v.t) + " High Cut");
        staple::setHelp (tone.knob (), "Roll off highs on the selected voice.", tag (v.t) + " High Cut");
        staple::setHelp (low, "Remove bass from the selected voice.", tag (v.t) + " Low Cut");
        configureDelay (time, field);
        staple::setHelp (time.knob (), "Set only this voice's delay in milliseconds.", tag (v.t) + " Delay");
        configureMotion (depth, speed);
        staple::setHelp (depth.knob (), "Set the depth of pitch drift for this voice.", tag (v.t) + " Motion");
        staple::setHelp (speed, "Set the speed of this voice's pitch drift.", tag (v.t) + " Rate");
        configurePitch (pitch, level);
        const auto voiceName = StringArray{"L+R", "Left", "Center", "Right"}[v.t] + " ";
        low.setTitle (voiceName + "Low Cut");
        tone.knob ().setTitle (voiceName + "High Cut");
        speed.setTitle (voiceName + "Rate");
        time.knob ().setTitle (voiceName + "Delay");
        depth.knob ().setTitle (voiceName + "Motion");
        pitch.knob ().setTitle (voiceName + "Pitch");
        level.setTitle (voiceName + "Level");
        staple::setHelp (level, "Set only this voice's gain.", tag (v.t) + " Level");
        power = staple::attachPowerToggle (pitch.knob (), v.param ("power"));
        power->activateOnEdit (pitch.knob ());
        on = std::make_unique<ParameterAttachment> (v.param ("power"), [this] (float n) {
            level.setEnabled (n > .5f);
            field.repaint ();
        });
        on->sendInitialUpdate ();
    }
    void show (bool selected)
    {
        for (auto *c : parts)
            if (c != &level)
            {
                c->setVisible (selected);
                if (selected)
                    c->toFront (false);
            }
    }
};
