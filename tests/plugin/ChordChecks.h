#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <plugkit/Units.h>
#include <numbers>
#include <algorithm>

namespace wide
{
using Buffer = juce::AudioBuffer<float>;
constexpr int reviewRate = 48000;

inline Buffer renderProcessor (juce::AudioProcessor &instance, const Buffer &tone, int sr)
{
    Buffer audio (tone);
    juce::MidiBuffer midi;
    const int block = 64;
    instance.prepareToPlay (sr, block);
    for (int i = 0; i < audio.getNumSamples (); i += block)
    {
        Buffer view (audio.getArrayOfWritePointers (), 2, i, std::min (block, audio.getNumSamples () - i));
        instance.processBlock (view, midi);
    }
    instance.releaseResources ();
    return audio;
}

// Strum one string every 8 ms. Slightly stretched harmonics keep the strings
// from repeating in lockstep with the playback heads.
inline Buffer strum (std::initializer_list<double> notes)
{
    Buffer audio (2, 9 * reviewRate);
    audio.clear ();
    int start = 0;
    for (double hz : notes)
    {
        const auto step = 2 * std::numbers::pi * hz / reviewRate;
        for (int h = 1; h <= 9; ++h)
        {
            const auto increment = step * h * (1. + .00003 * h * h);
            const auto gain = std::pow (h, -.8);
            for (int i = start; i < audio.getNumSamples (); ++i)
                audio.addSample (0, i, float (gain * std::sin ((i - start) * increment + .73 * h * h)));
        }
        start += reviewRate * 8 / 1000;
    }
    audio.applyGain (.6f / audio.getMagnitude (0, audio.getNumSamples ()));
    return audio;
}

// Measure the middle 90% of 50 ms windows after the initial strum.
inline bool checkChord (juce::AudioProcessor &insert, const char *name, std::initializer_list<double> notes)
{
    const auto dry = strum (notes);
    const auto mix = renderProcessor (insert, dry, reviewRate);
    constexpr int window = reviewRate / 20;
    std::vector<double> mono, balance;
    double input = 0, sides = 0, doubles = 0;
    for (int start = reviewRate; start < mix.getNumSamples (); start += window)
    {
        double source = 0, mid = 0;
        for (int i = start; i < start + window; ++i)
        {
            const double l = mix.getSample (0, i), r = mix.getSample (1, i), x = dry.getSample (0, i);
            const double m = .5 * (l + r), s = .5 * (l - r);
            source += x * x;
            mid += m * m;
            sides += s * s;
            doubles += (m - x) * (m - x);
        }
        input += source;
        mono.push_back (plugkit::powerToDecibels (mid / source));
        balance.push_back (
            plugkit::gainToDecibels (mix.getRMSLevel (0, start, window) / mix.getRMSLevel (1, start, window)));
        if (!std::isfinite (mono.back ()) || !std::isfinite (balance.back ()))
            return false;
    }
    auto span = [] (auto &v) {
        std::sort (v.begin (), v.end ());
        const auto trim = v.size () / 20;
        return v[v.size () - 1 - trim] - v[trim];
    };
    const auto fold = span (mono), drift = span (balance);
    const auto side = plugkit::powerToDecibels (sides / input), residual = plugkit::powerToDecibels (doubles / input);
    std::printf ("Chord %s, mono swing %.3f, L/R swing %.3f, side %.3f, mono residual %.3f dB\n", name, fold, drift, side,
                 residual);
    // Keep both stereo spread and audible doubles in mono. Silence cannot pass.
    return fold < .75 && drift < 1.5 && side > -19 && side < -14 && residual > -19 && residual < -14;
}

inline bool checkChords (juce::AudioProcessor &insert)
{
    bool ok = checkChord (insert, "E", {82.41, 123.47, 164.81, 207.65, 246.94, 329.63});
    ok &= checkChord (insert, "D5", {73.42, 110, 146.83});
    ok &= checkChord (insert, "A", {110, 164.81, 220, 277.18, 329.63});
    ok &= checkChord (insert, "G", {98, 123.47, 146.83, 196, 246.94, 392});
    ok &= checkChord (insert, "C", {130.81, 164.81, 196, 261.63, 329.63});
    return ok;
}
} // namespace wide
