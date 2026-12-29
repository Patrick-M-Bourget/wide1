#pragma once
#include <plugkit/InputStage.h>
#include <plugkit/NonFinite.h>
#include <plugkit/Glide.h>
#include <plugkit/Crossfade.h>
#include <plugkit/OnePole.h>
#include <plugkit/PitchShifter.h>
#include <plugkit/Units.h>
#include <plugkit/Svf.h>
#include <array>
#include "AlignedTap.h"

namespace wide
{
// Also draws the field trail. Integrate rate independently of style.
inline double drift (int style, double phase, int side)
{
    const bool right = side > 0;
    if (side == 0)
        phase += std::numbers::pi;
    if (style == 0)
        return .65 * std::sin (phase + (right ? std::numbers::pi / 4 : 0.0));
    if (style == 1)
        return .72 * std::sin (phase + (right ? 1.85 : 0.0)) +
               .28 * std::sin (phase * (right ? 1.41 : 1.71) + (right ? 2.1 : .7));
    return std::sin (phase + (right ? std::numbers::pi * 2 / 3 : 0.0));
}

enum class Listen
{
    mix,
    dry,
    wet
};
struct Settings
{
    struct Part
    {
        bool enabled;
        int style;
        double pan, levelDb, semitones, cents, delayMs, motion, rate, low, high;
        bool operator== (const Part &) const = default;
    };
    static bool shifting (double semitones, double cents, double motion)
    {
        return semitones != 0 || cents != 0 || motion != 0;
    }
    static constexpr float maxDelayMs = 52.f;
    static constexpr double nominalMinimumMs = plugkit::PitchShifter::shortestWindowSeconds * 500;
    std::array<Part, 3> parts{}; // left, center, right
    double mix = 0;
    bool bypass = false, mono = false, solo = false;
    Listen listen = Listen::mix;
    bool aligned = true;
    plugkit::InputSettings input;
    plugkit::OutputSettings output;
};

class RackDouble
{
    struct Glide : plugkit::Smoother
    {
        void aim (double v, double sampleRate, bool snap)
        {
            if (snap)
                configure (sampleRate * plugkit::glideTimeConstantSeconds, plugkit::dynamics::arrivalTolerance);
            plugkit::dynamics::glideTo (*this, v, snap);
        }
    };
    // Band-limit before reading faster than real time. Keep this history
    // separate so the unison and fine-detune taps stay full bandwidth.
    struct IntervalFilter
    {
        static constexpr int stages = 4;
        plugkit::SvfState state[stages];
        plugkit::SvfCoefficients coefficients[stages];
        double lastRatio = 0;

        float process (float x, double ratio, bool update)
        {
            if (ratio <= 1.)
            {
                if (lastRatio > 0)
                {
                    for (auto &section : state)
                        section.reset ();
                    lastRatio = 0;
                }
                return x;
            }
            if (lastRatio == 0 || (update && ratio != lastRatio))
            {
                // Butterworth pole pairs, with transition room below Nyquist.
                const auto g = plugkit::prewarpedGain (.43 / ratio, 1.);
                for (int i = 0; i < stages; ++i)
                    coefficients[i] = plugkit::svfCore (g, 2 * std::cos ((2 * i + 1) * std::numbers::pi / (4 * stages)));
                lastRatio = ratio;
            }
            double y = x;
            for (int i = 0; i < stages; ++i)
                y = state[i].step (coefficients[i], y).lowPass;
            return float (std::lerp (double (x), y, std::min (1., (ratio - 1.) * 20)));
        }
    };
    // Reduce slow reinforcement and cancellation with the lead. The signed
    // overlap is bounded by one since 2 |xy| <= x² + y².
    struct Overlap
    {
        double memory = 0, smooth = 0, cross = 0, energy = 0, amount = 0;
        void prepare (double sr)
        {
            memory = plugkit::dynamics::pole (12., sr);
            smooth = plugkit::dynamics::pole (6., sr);
            cross = energy = amount = 0;
        }
        double measure (double x, double y, bool attack)
        {
            // A new pick must not inherit the preceding note's correction.
            if (attack || (x == 0 && y == 0 && energy < 1.e-20))
                cross = energy = amount = 0;
            cross = std::lerp (2 * x * y, cross, memory);
            energy = std::lerp (x * x + y * y, energy, memory);
            amount = std::lerp (cross / (energy + 1.e-10), amount, smooth);
            return amount;
        }
    };
    struct Tone
    {
        plugkit::OnePoleState hp, lp;
        double apply (double z, double l, double h)
        {
            if (l > 0)
                z = hp.highPass ({0, l}, z);
            else
                hp.reset ();
            if (h < 1)
                z = lp.lowPass ({0, h}, z);
            else
                lp.reset ();
            return z;
        }
    };
    struct Double
    {
        plugkit::PitchShifter pitch;
        plugkit::DelayLine taps;
        Tone tone, reference;
        Glide gain, pan, time, shifted, low, high, engine, intervalMix;
        AlignedTap aligned;
        IntervalTap interval;
        IntervalFilter filter;
        Overlap overlap;
        double phase = 0, speed = 0, baseLag = 0;
        int side = 0;
        bool retune = false;
        Settings::Part part{};
        void prepare (double sr, int position)
        {
            side = position;
            phase = 0;
            tone = reference = {};
            constexpr auto window = plugkit::PitchShifter::shortestWindowSeconds;
            pitch.setWindowSeconds (window);
            pitch.prepare (sr, 1);
            interval.prepare (sr);
            filter = {};
            overlap.prepare (sr);
            baseLag = 1 + window * .5 * sr;
            aligned.prepare (sr);
            taps.prepare (3, plugkit::delaySamplesFor (Settings::maxDelayMs / 1000. + AlignedTap::extraSeconds, sr) + 1);
        }
        void tune ()
        {
            // 100% Motion is a swing of up to 10 cents about the static interval.
            double cents = part.cents;
            if (part.motion != 0)
                cents += .1 * part.motion * drift (part.style, phase, side);
            retune = false;
            pitch.setSemitones (part.semitones + .01 * cents);
        }
        void set (const Settings::Part &v, double sr, bool snap, bool align)
        {
            engine.aim (align && v.semitones == 0, sr, snap);
            if (!snap && part == v)
                return;
            // Static pitch changes still land on the same 16-sample control grid.
            retune = true;
            part = v;
            intervalMix.aim (v.semitones != 0, sr, snap);
            speed = 2 * std::numbers::pi * v.rate / sr;
            gain.aim (v.enabled ? plugkit::decibelsToGain (v.levelDb) * (side == 0 ? 1 : .5) : 0, sr, snap);
            pan.aim (v.pan / 100, sr, snap);
            time.aim (v.delayMs * sr / 1000, sr, snap);
            shifted.aim (Settings::shifting (v.semitones, v.cents, v.motion) ? 1 : 0, sr, snap);
            auto cutoff = [sr] (double hz) { return plugkit::onePole (std::min (hz, sr * .49), sr).G; };
            low.aim (v.low <= 20.001 ? 0 : cutoff (v.low), sr, snap);
            high.aim (v.high >= 19999.9 ? 1 : cutoff (v.high), sr, snap);
            if (snap)
            {
                tune ();
                pitch.snap ();
            }
        }
        void add (float x, double &left, double &right, bool update, double lead)
        {
            if (update && (retune || part.motion != 0))
                tune ();
            phase += speed;
            float pitched = x;
            // Keep Plugkit's ratio glide and history running across interval changes.
            const auto blend = intervalMix.next ();
            if (blend == 1.)
                pitch.pushFrame (&x);
            else
                pitch.processFrame (&pitched);
            if (blend > 0.)
            {
                const auto shiftedSample = interval.read (taps, baseLag, pitch.currentRatio (), std::abs (x));
                pitched = float (blend == 1. ? shiftedSample : std::lerp (double (pitched), shiftedSample, blend));
            }
            // Advance the history even while muted. Unison uses a fixed tap so
            // returning to it never freezes a moving head at an arbitrary delay.
            AlignedTap::writeSource (taps, x);
            IntervalTap::writeSource (taps, filter.process (x, blend > 0 ? pitch.currentRatio () : 1., update));
            taps.write (1, pitched);
            taps.advance ();
            const double samples = time.next ();
            auto tap = [&] (int ch, double d) {
                return taps.read (ch, 1 + std::max (0., d), plugkit::Interpolation::linear);
            };
            // Keep both histories live for automation, but only fetch a delayed
            // sample when it contributes to the blend.
            const double matched =
                part.semitones == 0 || !engine.isSettled ()
                    ? aligned.read (taps, 1. + std::max (samples, baseLag), pitch.currentRatio (), std::abs (x))
                    : 0.;
            const auto alignedMix = engine.next ();
            const double shiftedTap =
                alignedMix == 1. ? matched : std::lerp (double (tap (1, samples - baseLag)), matched, alignedMix);
            const auto moving = shifted.next ();
            const double y = moving == 1. ? shiftedTap : std::lerp (double (tap (0, samples)), shiftedTap, moving);
            const double l = low.next (), h = high.next ();
            double z = tone.apply (y, l, h);
            if (side != 0)
            {
                // Follow the same cuts as the double. Leave C, intervals,
                // fixed delays and wet-only playback at their original levels.
                const double correction = overlap.measure (x, z, aligned.attackStarted ()) * reference.apply (x, l, h);
                z -= .5 * lead * alignedMix * moving * correction;
            }
            z *= gain.next ();
            const double position = pan.next ();
            left += z * (1 - position);
            right += z * (1 + position);
        }
    };
    std::array<Double, 3> voices;
    plugkit::InputStage input;
    plugkit::OutputStage output;
    Glide dry, wet, mono, bypass;
    double sr = 0;
    unsigned clock = 0;
    bool first = true;

  public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        clock = 0;
        first = true;
        input.prepare (sr, 2);
        output.prepare (sr, 2);
        for (int i = 0; i < 3; ++i)
            voices[i].prepare (sr, i - 1);
    }
    void process (const Settings &s, float *left, float *right, int count)
    {
        input.setSettings (s.input, first);
        output.setSettings (s.output, 0, first);
        for (int i = 0; i < 3; ++i)
            voices[i].set (s.parts[i], sr, first, s.aligned);
        // Parallel insert: unity lead through 50%, nominal voice levels at 30%.
        const auto listen = s.solo ? Listen::wet : s.listen;
        dry.aim (listen == Listen::dry ? 1 : listen == Listen::wet ? 0 : std::min (1., 2 * (1 - s.mix)), sr, first);
        wet.aim (listen == Listen::dry ? 0 : listen == Listen::wet ? 1 : s.mix / .30, sr, first);
        mono.aim (s.mono, sr, first);
        bypass.aim (s.bypass, sr, first);
        first = false;
        constexpr int chunk = 128;
        float original[2][chunk];
        while (count > 0)
        {
            const int n = std::min (chunk, count);
            float *channels[] = {left, right};
            plugkit::AudioBlock block{channels, 2, n};
            plugkit::silenceNonFinite (block);
            for (int c = 0; c < 2; ++c)
                std::copy_n (channels[c], n, original[c]);
            input.process (block);
            for (int i = 0; i < n; ++i)
            {
                const bool update = (clock++ % 16) == 0;
                const float a = left[i], b = right[i];
                double l = 0, r = 0;
                const double d = dry.next (), w = wet.next ();
                voices[0].add (a, l, r, update, d);
                voices[1].add (.5f * (a + b), l, r, update, d);
                voices[2].add (b, l, r, update, d);
                left[i] = float (d * a + w * l);
                right[i] = float (d * b + w * r);
            }
            output.process (block);
            plugkit::crossfade (bypass, block, [&] (int ch, int i) { return original[ch][i]; });
            for (int i = 0; i < n; ++i)
            {
                const double fold = mono.next () * .5;
                const double a = left[i], b = right[i];
                left[i] = float (std::lerp (a, b, fold));
                right[i] = float (std::lerp (b, a, fold));
            }
            count -= n;
            left += n;
            right += n;
        }
    }
};
} // namespace wide
