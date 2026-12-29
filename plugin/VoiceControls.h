#pragma once

static float readParam (WideProcessor &p, const String &id)
{
    return plainValue (p.parameter (id));
}
static float pairTime (WideProcessor &p, int target)
{
    return pairTime (readParam (p, "delay_ms"), readParam (p, "timing_spread"), target);
}

// Local, unhosted controls show absolute values. Only the stored offsets
// receive gestures, so a pair adjustment is independent of selection and undo.
struct VoiceValue final : private AudioProcessorParameter::Listener
{
    WideProcessor &p;
    int target;
    String key, base;
    RangedAudioParameter &stored;
    bool logarithmic, updating = false;
    AudioParameterFloat dial;
    std::vector<std::unique_ptr<ParameterAttachment>> links;
    static String unitFor (const String &key)
    {
        if (key == "motion")
            return "%";
        if (key == "fine")
            return "ct";
        if (key == "time")
            return "ms";
        return "Hz";
    }
    VoiceValue (WideProcessor &processor, int t, String k, String b, NormalisableRange<float> range, float initial,
                std::function<String (double)> fmt)
        : p (processor), target (t), key (k), base (b),
          stored (p.parameter (t != Center && k == "time" ? String ("delay_ms") : vid (t, k))),
          logarithmic (k == "rate" || k == "low" || k == "high"),
          dial (ParameterID ("view_" + vid (t, k), 1),
                StringArray{"L+R", "Left", "Center", "Right"}[t] + " " + (k == "fine" ? String ("Detune") : k), range,
                initial,
                AudioParameterFloatAttributes ()
                    .withLabel (unitFor (k))
                    .withStringFromValueFunction ([fmt] (float n, int) { return fmt (n); })
                    .withValueFromStringFunction (parseUnit (unitFor (k))))
    {
        auto listen = [this] (RangedAudioParameter &param) {
            links.push_back (std::make_unique<ParameterAttachment> (param, [this] (float) { refresh (); }));
        };
        listen (stored);
        if (t != Center)
        {
            if (!sideTime ())
                listen (p.parameter (base));
            if (key == "time")
                listen (p.parameter ("timing_spread"));
        }
        refresh ();
        dial.addListener (this);
    }
    ~VoiceValue () override { dial.removeListener (this); }
    float reference () const
    {
        if (key == "time")
            return pairTime (p, target);
        return readParam (p, base) * (key == "fine" && target == Right ? -1.f : 1.f);
    }
    bool sideTime () const { return key == "time" && target != Center; }
    void refresh ()
    {
        const ScopedValueSetter<bool> guard (updating, true);
        const float raw = plainValue (stored);
        const float value =
            sideTime () ? reference () : voiceValue (target, raw, target == Center ? 0 : reference (), logarithmic);
        const float norm = dial.convertTo0to1 (value);
        if (std::abs (dial.convertTo0to1 (dial.get ()) - norm) > 1.e-7f)
            dial.setValueNotifyingHost (norm);
    }
    void parameterValueChanged (int, float) override
    {
        if (updating)
            return;
        float n = dial.get ();
        if (sideTime ())
        {
            // One edit writes both coordinates. Freeze the other side before changing either.
            const float other = pairTime (p, target == Left ? Right : Left);
            const ScopedValueSetter<bool> guard (updating, true);
            p.set ("delay_ms", (n + other) * .5f);
            p.set ("timing_spread", (n - other) * (target == Left ? .5f : -.5f));
            return;
        }
        float raw = target == Center ? n : logarithmic ? std::log2 (n / reference ()) : n - reference ();
        stored.setValueNotifyingHost (stored.convertTo0to1 (raw));
    }
    void parameterGestureChanged (int, bool begin) override
    {
        if (sideTime ())
        {
            for (auto id : {"delay_ms", "timing_spread"})
            {
                auto &param = p.parameter (id);
                if (begin)
                    param.beginChangeGesture ();
                else
                    param.endChangeGesture ();
            }
            return;
        }
        if (begin)
            stored.beginChangeGesture ();
        else
            stored.endChangeGesture ();
    }
};
struct Voice
{
    WideProcessor &p;
    int t;
    RangedAudioParameter &param (String k) const { return p.parameter (vid (t, k)); }
    float value (String k) const { return readParam (p, vid (t, k)); }
    bool on () const { return value ("power") > .5f; }
    VoiceValue fine{p,        t, "fine", "detune", {-40, 40, 1}, t == Left ? defaultCents : t == Right ? -defaultCents : 0.f,
                    centsText};
    VoiceValue time{p,
                    t,
                    "time",
                    "delay_ms",
                    {0, maxDelay, delayStep},
                    t == Center ? unisonMs : pairTime (defaultDelay, defaultSpread, t),
                    timeLabel};
    VoiceValue motion{p, t, "motion", "motion", {0, 100, 1}, t == Center ? 0.f : defaultMotion, valueText::percent};
    VoiceValue rate{p,           t,       "rate", "motion_rate", parameterTable::logarithmic (slowestRate, fastestRate),
                    defaultRate, rateText};
    VoiceValue high{p,
                    t,
                    "high",
                    "highcut",
                    parameterTable::logarithmic (1000, 20000),
                    t == Center ? 20000.f : defaultHigh,
                    [] (double hz) { return hz >= 19999.9 ? String ("Off") : valueText::frequency (hz); }};
    VoiceValue low{
        p, t, "low", "lowcut", parameterTable::logarithmic (20, 1000), t == Center ? 20.f : defaultLow, [] (double hz) {
            return hz <= 20.001 ? String ("Off") : valueText::frequency (hz);
        }};
};
