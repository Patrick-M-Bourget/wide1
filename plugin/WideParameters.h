#pragma once
#include "WideProcessor.h"

static auto parseUnit (String unit)
{
    return [unit] (const String &s) { return float (staple::parseValue (s, unit).value_or (0)); };
}
// Both coordinates can land between whole milliseconds. Retain only the
// extra decimal places needed to distinguish the current Delay or Spread.
String delayText (double value, int minimumDecimals)
{
    int places = minimumDecimals;
    while (places < 3 && std::abs (value * std::pow (10., places) - std::round (value * std::pow (10., places))) > .005)
        ++places;
    return valueText::time (value, {places, places});
}
String directionalSpread (double n)
{
    if (std::abs (n) < .001)
        return "0 ms";
    return String (n > 0 ? "L +" : "R +") + delayText (std::abs (n), 1);
}
static std::optional<double> parseSpread (const String &text)
{
    auto parse = [] (const String &v) { return staple::parseValue (v, "ms"); };
    auto s = text.trim ().toUpperCase ();
    bool r = s.startsWith ("R"), l = s.startsWith ("L");
    if (!r && !l)
        return parse (text);
    auto n = parse (s.substring (1).trim ().trimCharactersAtStart ("+").toLowerCase ());
    if (n && *n >= 0)
        return r ? -*n : *n;
    return {};
}
String timeLabel (double value)
{
    return delayText (value, 0);
}
String rateText (double hz)
{
    return valueText::frequency (hz, {2});
}
String intervalText (double value)
{
    return valueText::semitones (roundToInt (value));
}
String levelText (double value)
{
    return valueText::signedDb (value);
}
String centsText (double value)
{
    return valueText::semitones (roundToInt (value), false) + " ct";
}
// State contains the pair bases, side offsets and absolute center controls.
static WideProcessor::Param voiceParameter (int target, const String &key)
{
    const bool c = target == Center;
    const ParameterID id (vid (target, key), 1);
    const String prefix = StringArray{"", "Left ", "Center ", "Right "}[target];
    const String name = prefix + (key == "st" ? "Pitch" : key.substring (0, 1).toUpperCase () + key.substring (1));
    if (key == "pan")
        return std::make_unique<AudioParameterFloat> (
            id, prefix + (c ? "Pan" : "Pan Offset"),
            NormalisableRange<float> (c ? -maxWidth : -2 * maxWidth, c ? maxWidth : 2 * maxWidth, 1), 0.f,
            AudioParameterFloatAttributes ().withLabel ("%"));
    if (key == "power")
        return std::make_unique<AudioParameterBool> (id, name, !c);
    if (key == "style")
        return std::make_unique<AudioParameterChoice> (id, name, styleNames, 1);
    if (key == "st" || key == "level")
    {
        bool level = key == "level";
        auto a =
            AudioParameterFloatAttributes ()
                .withLabel (level ? "dB" : "st")
                .withStringFromValueFunction ([level] (float v, int) { return level ? levelText (v) : intervalText (v); })
                .withValueFromStringFunction (parseUnit (level ? "dB" : "st"));
        return std::make_unique<AudioParameterFloat> (
            id, name, NormalisableRange<float> (level ? -36.f : -12.f, level ? 0.f : 12.f, 1.f),
            level ? (c ? -16.f : -12.f) : (c ? -12.f : 0.f), a);
    }
    // L and R store deviations from the pair controls. C uses absolute values.
    struct Spec
    {
        const char *key;
        const char *label;
        float span, initial, lo, hi, step;
        const char *unit;
    };
    static constexpr Spec specs[] = {{"fine", "Detune", 70, 0, -40, 40, 1, "ct"},
                                     {"time", "Delay", 0, unisonMs, 0, maxDelay, delayStep, "ms"},
                                     {"motion", "Motion", 100, 0, 0, 100, 1, "%"},
                                     {"rate", "Rate", 10, defaultRate, slowestRate, fastestRate, 0, "Hz"},
                                     {"high", "High Cut", 10, 20000, 1000, 20000, 0, "Hz"},
                                     {"low", "Low Cut", 10, 20, 20, 1000, 0, "Hz"}};
    for (const auto &d : specs)
        if (key == d.key)
        {
            const bool log = d.step == 0;
            const auto range = c && log ? parameterTable::logarithmic (d.lo, d.hi)
                                        : NormalisableRange<float> (c ? d.lo : -d.span, c ? d.hi : d.span, d.step);
            const String unit = !c && log ? "oct" : d.unit;
            auto attrs = AudioParameterFloatAttributes ().withLabel (unit);
            if (log)
            {
                // Host text must survive normalization. Keep the underlying automation continuous.
                attrs = attrs.withValueFromStringFunction (parseUnit (unit))
                            .withStringFromValueFunction ([c, rate = key == "rate"] (float value, int) {
                                if (c)
                                    return rate ? rateText (value) : valueText::frequency (value);
                                return valueText::q (std::abs (value) < .00005f ? 0.f : value, 4);
                            });
            }
            return std::make_unique<AudioParameterFloat> (
                id, prefix + d.label + (c ? "" : " Offset"), range, c ? d.initial : 0.f, attrs);
        }
    jassertfalse;
    return {};
}
static WideProcessor::Param sharedParameter (const String &key)
{
    auto id = ParameterID (key, 1);
    auto number = [&] (String name, float lo, float hi, float v, String unit) {
        auto attrs = AudioParameterFloatAttributes ()
                         .withLabel (unit)
                         .withStringFromValueFunction ([unit] (float n, int) {
                             if (unit == "%")
                                 return valueText::percent (n);
                             return centsText (n);
                         })
                         .withValueFromStringFunction (parseUnit (unit));
        return std::make_unique<AudioParameterFloat> (id, name, NormalisableRange<float> (lo, hi, 1), v, attrs);
    };
    if (key == "width")
        return number ("Width", 0, maxWidth, 100, "%");
    if (key == "mix")
        return number ("Mix", 0, 100, 30, "%");
    if (key == "detune")
        return number ("Detune", 0, 30, defaultCents, "ct");
    if (key == "motion")
        return number ("Motion", 0, 100, defaultMotion, "%");
    if (key == "motion_rate")
    {
        auto attrs = AudioParameterFloatAttributes ()
                         .withLabel ("Hz")
                         .withStringFromValueFunction ([] (float hz, int) { return rateText (hz); })
                         .withValueFromStringFunction (parseUnit ("Hz"));
        return std::make_unique<AudioParameterFloat> (id, "Rate", parameterTable::logarithmic (slowestRate, fastestRate),
                                                      defaultRate, attrs);
    }
    if (key == "timing_spread")
    {
        auto attrs = AudioParameterFloatAttributes ()
                         .withLabel ("ms")
                         .withStringFromValueFunction ([] (float v, int) { return directionalSpread (v); })
                         .withValueFromStringFunction (
                             [] (const String &s) { return float (parseSpread (s).value_or (defaultSpread)); });
        return std::make_unique<AudioParameterFloat> (
            id, "Spread", NormalisableRange<float> (-maximumSpread, maximumSpread, delayStep / 2), defaultSpread, attrs);
    }
    if (key == "delay_ms")
        return std::make_unique<AudioParameterFloat> (
            id, "Delay", NormalisableRange<float> (0.f, maxDelay, delayStep / 2), defaultDelay,
            AudioParameterFloatAttributes ()
                .withLabel ("ms")
                .withStringFromValueFunction ([] (float n, int) { return timeLabel (n); })
                .withValueFromStringFunction (parseUnit ("ms")));
    if (key == "lowcut" || key == "highcut")
    {
        const bool low = key == "lowcut";
        const auto range = low ? parameterTable::logarithmic (20, 1000) : parameterTable::logarithmic (1000, 20000);
        auto attrs = AudioParameterFloatAttributes ()
                         .withLabel ("Hz")
                         .withStringFromValueFunction ([low] (float hz, int) {
                             return (low ? hz <= 20 : hz >= 20000) ? String ("Off") : valueText::frequency (hz);
                         })
                         .withValueFromStringFunction ([low] (const String &s) {
                             if (s.trim ().equalsIgnoreCase ("Off"))
                                 return low ? 20.f : 20000.f;
                             return float (staple::parseValue (s, "Hz").value_or (low ? defaultLow : defaultHigh));
                         });
        return std::make_unique<AudioParameterFloat> (id, low ? "Low Cut" : "High Cut", range,
                                                      low ? defaultLow : defaultHigh, attrs);
    }
    if (key == "pair_style")
        return std::make_unique<AudioParameterChoice> (id, "Pair Style Reference", styleNames, 1,
                                                       AudioParameterChoiceAttributes ().withAutomatable (false));
    jassertfalse;
    return {};
}
static AudioProcessorValueTreeState::ParameterLayout wideLayout ()
{
    AudioProcessorValueTreeState::ParameterLayout params;
    params.add (std::make_unique<AudioParameterBool> (ParameterID ("global_bypass", 1), "Global Bypass", false));
    addInputParameters (params);
    for (auto key :
         {"width", "detune", "delay_ms", "timing_spread", "motion", "motion_rate", "lowcut", "highcut", "pair_style", "mix"})
        params.add (sharedParameter (key));
    for (int t : {Left, Center, Right})
        for (auto key : {"power", "level", "pan", "style", "st", "fine", "time", "motion", "rate", "low", "high"})
        {
            if (t != Center && String (key) == "time")
                continue;
            params.add (voiceParameter (t, key));
        }
    addOutputParameters (params, OutputParameterIds::withoutAutoGain ());
    return params;
}
#include "VoicePresets.h"
static Session::Config sessionConfig (WideProcessor &p, File settings, File presets)
{
    Session::Config c;
    c.presetType = "wide1";
    c.migrate = [&p] (ValueTree &tree) {
        // A DAW restore may arrive without an editor or off the message thread.
        if (tree.hasProperty ("editorWidth"))
            return;
        // Pre-plugin preview presets stored a few names borrowed from the Gallery.
        for (auto [oldName, newName] :
             std::initializer_list<std::pair<const char *, const char *>>{{"pitch", "detune"},
                                                                          {"echo_ms", "delay_ms"},
                                                                          {"feedback", "center_level"},
                                                                          {"delay_wow", "motion"},
                                                                          {"wheel_power", "center_power"},
                                                                          {"layer_st", "center_st"},
                                                                          {"tone", "highcut"},
                                                                          {"delay_style", "pair_style"},
                                                                          {"bypass", "global_bypass"}})
        {
            auto item = tree.getChildWithProperty ("id", oldName);
            if (item.isValid () && !tree.getChildWithProperty ("id", newName).isValid ())
                item.setProperty ("id", newName, nullptr);
        }
        // Editor focus is a factory hint, never an automatable sound setting.
        if (p.onPreset)
        {
            auto flag = [&] (String id, bool fallback) {
                return float (tree.getChildWithProperty ("id", id).getProperty ("value", fallback)) > .5f;
            };
            bool left = flag ("pair_power", true) && flag ("left_power", true),
                 right = flag ("pair_power", true) && flag ("right_power", true);
            int automatic = left && right                  ? Pair
                            : left                         ? Left
                            : right                        ? Right
                            : flag ("center_power", false) ? Center
                                                           : Pair;
            p.onPreset (jlimit (0, 3, int (tree.getProperty ("editTarget", automatic))));
        }
        // Fold legacy timing trims into the mean and signed half-difference.
        auto mean = tree.getChildWithProperty ("id", "delay_ms");
        auto gap = tree.getChildWithProperty ("id", "timing_spread");
        auto l = tree.getChildWithProperty ("id", "left_time"), r = tree.getChildWithProperty ("id", "right_time");
        if (mean.isValid () && gap.isValid () && (float (l["value"]) != 0 || float (r["value"]) != 0))
        {
            const float m = mean["value"], g = jmin (m, float (gap["value"]));
            const float a = jlimit (0.f, maxDelay, m + g + float (l["value"])),
                        b = jlimit (0.f, maxDelay, m - g + float (r["value"]));
            mean.setProperty ("value", (a + b) * .5f, nullptr);
            gap.setProperty ("value", (a - b) * .5f, nullptr);
            if (l.isValid ())
                l.setProperty ("value", 0, nullptr);
            if (r.isValid ())
                r.setProperty ("value", 0, nullptr);
        }
        auto legacy = tree.getChildWithProperty ("id", "space");
        if (legacy.isValid () && !tree.getChildWithProperty ("id", "center_st").isValid ())
        {
            constexpr int oldIntervals[]{-12, -7, 7, 12};
            const int index = jlimit (0, 3, int (legacy["value"]));
            legacy.setProperty ("id", "center_st", nullptr);
            legacy.setProperty ("value", oldIntervals[index], nullptr);
        }
        // Old previews had a fixed offset per style. Retain its magnitude on import.
        if (!tree.getChildWithProperty ("id", "timing_spread").isValid ())
        {
            auto style = tree.getChildWithProperty ("id", "pair_style");
            if (style.isValid ())
            {
                constexpr float offsets[]{1.5f, defaultSpread, 3.5f};
                auto spread = style.createCopy ();
                spread.setProperty ("id", "timing_spread", nullptr);
                spread.setProperty ("value", offsets[jlimit (0, 2, int (style["value"]))], nullptr);
                tree.appendChild (spread, nullptr);
            }
        }
        // Supply defaults for new slots, even when loading an older full snapshot.
        const bool old = tree["partial"].toString () == "1" || !tree.getChildWithProperty ("id", "center_pan").isValid ();
        if (old)
        {
            for (auto *item : p.getParameters ())
            {
                auto &param = *dynamic_cast<RangedAudioParameter *> (item);
                auto key = param.getParameterID ();
                if (!(key.startsWith ("left_") || key.startsWith ("right_") || key.startsWith ("center_") ||
                      key.startsWith ("pair_") || key == "highcut" || key == "lowcut" || key == "center_st" ||
                      key == "center_level"))
                    continue;
                if (tree.getChildWithProperty ("id", key).isValid ())
                    continue;
                ValueTree slot ("PARAM");
                slot.setProperty ("id", key, nullptr);
                float n = param.convertFrom0to1 (param.getDefaultValue ());
                if (key == "left_style" || key == "right_style")
                    n = tree.getChildWithProperty ("id", "pair_style").getProperty ("value", 1);
                slot.setProperty ("value", n, nullptr);
                tree.appendChild (slot, nullptr);
            }
            for (int i = tree.getNumChildren (); --i >= 0;)
                if (tree.getChild (i)["id"].toString ().startsWith ("band") &&
                    !p.parameterState ().getParameter (tree.getChild (i)["id"].toString ()))
                    tree.removeChild (i, nullptr);
        }
        // Older previews held a separate pair mute and relative trim. Fold
        // those into the two actual voices once, including old user presets.
        auto master = tree.getChildWithProperty ("id", "pair_power");
        auto gain = tree.getChildWithProperty ("id", "pair_level");
        for (int side : {Left, Right})
        {
            auto power = tree.getChildWithProperty ("id", vid (side, "power"));
            if (master.isValid () && float (master["value"]) < .5f && power.isValid ())
                power.setProperty ("value", 0, nullptr);
            auto amount = tree.getChildWithProperty ("id", vid (side, "level"));
            if (gain.isValid () && amount.isValid ())
                amount.setProperty ("value", jlimit (-36.f, 0.f, float (amount["value"]) + float (gain["value"])), nullptr);
        }
        if (master.isValid ())
            master.setProperty ("value", 1, nullptr);
        if (gain.isValid ())
            gain.setProperty ("value", 0, nullptr);
        // Missing controls on partial factory recipes reset to parameter defaults.
        tree.removeProperty ("partial", nullptr);
        tree.removeProperty ("editTarget", nullptr);
    };
    c.productName = "wide1";
    c.presetFileExtension = ".wide1preset";
    c.userSettingsFile = settings == File () ? UserSettings::defaultFile (c.productName) : std::move (settings);
    c.presetFolder = std::move (presets);
    c.window = {{W, H}, {W, H}, {W, H}};
    c.factoryPresets = factoryBank ();
    return c;
}
