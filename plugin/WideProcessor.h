#pragma once

#include <wide1/RackDouble.h>
#include <plugkit/OutputLevelTap.h>
#include <plugkit/ui/ClipLights.h>
#include <plugkit/ui/OutputParameters.h>
#include <plugkit/ui/Session.h>
#include <plugkit/ui/UserSettings.h>

namespace wide
{
struct Meters : plugkit::ui::OutputLevelSource
{
    plugkit::OutputLevelTap taps[2];
    plugkit::ui::ClipLights lights;
    double rms[2]{plugkit::levelFloorDb, plugkit::levelFloorDb};
    int outputLevelChannels () const override { return 2; }
    plugkit::OutputLevel readOutputLevel (int ch) override
    {
        auto value = taps[ch].read ();
        rms[ch] = value.rmsDb;
        return lights.note (ch, value);
    }
    bool isClipLit (int ch) const override { return lights.isLit (ch); }
    void clearClipLights () override { lights.clear (); }
};
} // namespace wide

constexpr float defaultRate = .21f, defaultLow = 140.f, defaultHigh = 12000.f;
constexpr float slowestRate = .05f, fastestRate = 5.f;
constexpr float maxWidth = 150.f, maxDelay = wide::Settings::maxDelayMs, delayStep = .05f;
constexpr float defaultSpread = 3.f, maximumSpread = maxDelay / 2, unisonMs = 18.f;
constexpr float defaultDelay = 13.f, defaultCents = 9.f, defaultMotion = 24.f;
static const StringArray styleNames{"Tight", "Rack", "Chorus"};

enum Target
{
    Pair,
    Left,
    Center,
    Right
};
static String code (int t)
{
    return StringArray{"pair", "left", "center", "right"}[t];
}
static String tag (int t)
{
    return StringArray{"L+R", "L", "C", "R"}[t];
}
static String vid (int t, const String &field)
{
    return code (t) + "_" + field;
}
static float pairTime (float mean, float spread, int target)
{
    const float limit = jmin (mean, maxDelay - mean);
    return mean + (target == Left ? 1.f : -1.f) * jlimit (-limit, limit, spread);
}
static float voicePan (int t, float offset, float width)
{
    return jlimit (-maxWidth, maxWidth, offset + (t == Center ? 0 : t == Left ? -width : width));
}
static float voiceValue (int t, float raw, float base, bool logarithmic)
{
    return t == Center ? raw : logarithmic ? base * std::exp2 (raw) : base + raw;
}

// Convert through the parameter range just like the editor. JUCE's cached
// denormalised float may lie slightly off the step grid after a restore.
static float plainValue (const RangedAudioParameter &parameter)
{
    return parameter.convertFrom0to1 (parameter.getValue ());
}

class WideProcessor;
static AudioProcessorValueTreeState::ParameterLayout wideLayout ();
static Session::Config sessionConfig (WideProcessor &, File, File);

class WideProcessor : public AudioProcessor
{
    struct Raw
    {
        RangedAudioParameter &parameter;
        float get () const { return plainValue (parameter); }
    };
    AudioProcessorValueTreeState state{*this, nullptr, "wide1", wideLayout ()};
    Raw raw (const String &id) { return {parameter (id)}; }
    // Bind once, before any host callback. No editor or String operations on the audio thread.
    struct VoiceReader
    {
        WideProcessor &p;
        int t;
        Raw get (const char *key) const { return p.raw (vid (t, key)); }
        Raw power = get ("power"), style = get ("style"), pan = get ("pan"), level = get ("level"), st = get ("st"),
            fine = get ("fine"), motion = get ("motion"), rate = get ("rate"), low = get ("low"), high = get ("high");
    };
    VoiceReader voices[3] = {{*this, Left}, {*this, Center}, {*this, Right}};
    Raw width = raw ("width"), mix = raw ("mix"), detune = raw ("detune"), motion = raw ("motion"),
        rate = raw ("motion_rate"), low = raw ("lowcut"), high = raw ("highcut"), delay = raw ("delay_ms"),
        spread = raw ("timing_spread"), centerTime = raw ("center_time"), inGain = raw ("input_gain"),
        inPan = raw ("input_pan"), bypass = raw (globalBypassId);
    OutputParameterReader output{state, OutputParameterIds::withoutAutoGain ()};
    wide::RackDouble engine;
    void play (AudioBuffer<float> &b, bool hostBypassed)
    {
        ScopedNoDenormals guard;
        const int n = b.getNumSamples ();
        if (n == 0 || b.getNumChannels () < 2)
            return;
        if (getMainBusNumInputChannels () == 1)
            b.copyFrom (1, 0, b, 0, 0, n);
        auto s = sound (!isNonRealtime ());
        s.bypass |= hostBypassed;
        engine.process (s, b.getWritePointer (0), b.getWritePointer (1), n);
        for (int c = 0; c < 2; ++c)
            meters.taps[c].process (b.getReadPointer (c), n);
    }

  public:
    using Param = std::unique_ptr<RangedAudioParameter>;
    std::function<void (int)> onPreset;
    Session session;
    wide::Meters meters;
    std::atomic<int> soloTarget{-1};
    std::atomic<bool> monitorMono{false};
    explicit WideProcessor (File settings = {}, File presets = {})
        : AudioProcessor (BusesProperties ()
                              .withInput ("Input", AudioChannelSet::stereo (), true)
                              .withOutput ("Output", AudioChannelSet::stereo (), true)),
          session (*this, state, sessionConfig (*this, std::move (settings), std::move (presets)))
    {
    }
    AudioProcessorValueTreeState &parameterState () { return state; }
    RangedAudioParameter &parameter (const String &key)
    {
        auto *a = state.getParameter (key);
        jassert (a);
        return *a;
    }
    void set (const String &key, float plain)
    {
        auto &a = parameter (key);
        a.setValueNotifyingHost (a.convertTo0to1 (plain));
    }
    wide::Settings sound (bool monitoring = true) const
    {
        wide::Settings s;
        const int solo = monitoring ? soloTarget.load () : -1;
        s.solo = solo >= 0;
        s.mono = monitoring && monitorMono.load ();
        s.mix = mix.get () / 100.;
        s.bypass = bypass.get () > .5f;
        s.input = {inGain.get (), inPan.get () / 100.};
        s.output = output.read ();
        const float w = width.get (), cents = detune.get (), ms = delay.get (), gap = spread.get (), amount = motion.get (),
                    speed = rate.get (), hp = low.get (), lp = high.get ();
        for (const auto &v : voices)
        {
            const int t = v.t;
            const bool heard = !s.solo || solo == t || (solo == Pair && t != Center);
            // Preserve exact reset points across normalised logarithmic round trips.
            const auto hz = [t] (float value, float base, float min, float max, float initial) {
                float result = jlimit (min, max, voiceValue (t, value, base, true));
                return approximatelyEqual (result, initial) ? initial : result;
            };
            s.parts[t - Left] = {
                v.power.get () > .5f && heard,
                roundToInt (v.style.get ()),
                voicePan (t, v.pan.get (), w),
                v.level.get (),
                v.st.get (),
                std::round (jlimit (-40.f, 40.f, voiceValue (t, v.fine.get (), t == Right ? -cents : cents, false))),
                t == Center ? centerTime.get () : pairTime (ms, gap, t),
                std::round (jlimit (0.f, 100.f, voiceValue (t, v.motion.get (), amount, false))),
                hz (v.rate.get (), speed, slowestRate, fastestRate, defaultRate),
                hz (v.low.get (), hp, 20, 1000, defaultLow),
                hz (v.high.get (), lp, 1000, 20000, defaultHigh)};
        }
        return s;
    }
    bool isBusesLayoutSupported (const BusesLayout &layout) const override
    {
        const auto in = layout.getMainInputChannelSet ();
        return layout.getMainOutputChannelSet () == AudioChannelSet::stereo () &&
               (in == AudioChannelSet::mono () || in == AudioChannelSet::stereo ());
    }
    void prepareToPlay (double sr, int) override
    {
        engine.prepare (sr);
        for (auto &m : meters.taps)
            m.prepare (sr);
    }
    void releaseResources () override {}
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;
    void processBlock (AudioBuffer<float> &b, MidiBuffer &) override { play (b, false); }
    void processBlockBypassed (AudioBuffer<float> &b, MidiBuffer &) override { play (b, true); }
    AudioProcessorEditor *createEditor () override;
    bool hasEditor () const override { return true; }
    const String getName () const override { return "wide1"; }
    bool acceptsMidi () const override { return false; }
    bool producesMidi () const override { return false; }
    bool isMidiEffect () const override { return false; }
    double getTailLengthSeconds () const override { return .15; }
    int getNumPrograms () override { return 1; }
    int getCurrentProgram () override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String &) override {}
    void getStateInformation (MemoryBlock &data) override
    {
        if (auto xml = session.saved ().createXml ())
            copyXmlToBinary (*xml, data);
    }
    void setStateInformation (const void *data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            if (session.restore (ValueTree::fromXml (*xml)))
                meters.clearClipLights ();
    }
};
