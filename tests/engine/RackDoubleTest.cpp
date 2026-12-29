// Standalone DSP checks. Keep AllocationGuard's global operators out of the app.
#include "ReviewRates.h"
#include <wide1/RackDouble.h>
#include <plugkit/test/AllocationGuard.h>
#include <plugkit/test/Modulation.h>
#include <chrono>
#include <cstdio>
#include <catch2/catch_test_macros.hpp>
#include <vector>
#include <limits>

using namespace wide;
constexpr int rate = 48000;
constexpr double tau = 2. * std::numbers::pi;

// A unity-gain isolated wet pair, no cuts, no drift. Each channel
// probes one direction at the same nominal delay.
static Settings probe (double cents, bool matched)
{
    Settings s;
    s.listen = Listen::wet;
    s.aligned = matched;
    const auto semitones = std::round (cents / 100.);
    cents -= semitones * 100.;
    for (int ch = 0; ch < 3; ++ch)
        s.parts[ch] = {ch != 1, 1, (ch - 1) * 100., 0, (1 - ch) * semitones, (1 - ch) * cents, 10, 0, .21, 20, 20000};
    return s;
}

// Exercise the insert itself. Keep the shifted voice isolated from the dry lead.
static bool intervalPitch ()
{
    using namespace plugkit::test;
    for (int st : {-12, -7, 7, 12})
    {
        const auto s = probe (100 * st, false);
        RackDouble insert;
        std::vector<float> left (rate), right (rate);
        auto renderTone = [&] (double hz) {
            insert.prepare (rate);
            for (int i = 0; i < rate; ++i)
                left[i] = right[i] = float (.5 * std::sin (tau * hz * i / rate));
            insert.process (s, left.data (), right.data (), rate);
        };
        if (st > 0)
        {
            // Check the passband as well as energy folding back from above Nyquist.
            for (double hz : {6000., st == 7 ? 18000. : 16000.})
            {
                renderTone (hz);
                double power = 0;
                for (int i = rate / 4; i < rate; ++i)
                    power += double (left[i]) * left[i];
                const auto db = plugkit::powerToDecibels (power / (.125 * (rate - rate / 4)));
                const bool pass = hz == 6000. ? std::abs (db) < 1 : db < -40;
                std::fprintf (stderr, "%s %+d st at %.0f Hz, %.2f dB relative output\n", pass ? "PASS" : "FAIL", st, hz, db);
                if (!pass)
                    return false;
            }
        }
        for (double hz : {65.41, 82.41, 110., 196., 329.63, 440.})
        {
            renderTone (hz);
            const auto expected = hz * std::exp2 (st / 12.);
            const auto track =
                voiced (pitchTrack ({left.begin () + rate / 4, left.end ()}, rate, {expected * .7, expected * 1.5, .03}));
            double error = 0;
            for (const auto &r : track)
                error += std::abs (cents (r.value, expected));
            const bool pass = track.size () >= 20 && error < 3 * track.size ();
            std::fprintf (stderr, "%s %+d st at %.2f Hz, %.2f ct mean absolute error\n", pass ? "PASS" : "FAIL", st, hz,
                          error / std::max<size_t> (1, track.size ()));
            if (!pass)
                return false;
        }
    }
    return true;
}

static bool sustain ()
{
    constexpr int n = rate * 16, window = rate / 20;
    std::vector<float> input (n), left, right;
    bool ok = true;
    std::puts ("hz,cents,stock_min_db,aligned_min_db,aligned_max_db");
    for (double hz : {82.41, 110., 146.83, 196., 220., 329.63, 440., 450., 500., 880., 1760.})
    {
        for (int i = 0; i < n; ++i)
            input[i] = float (std::sin (tau * hz * i / rate));
        double stock[2]{};
        for (bool match : {false, true})
        {
            auto s = probe (9, match);
            RackDouble engine;
            engine.prepare (rate);
            left = right = input;
            engine.process (s, left.data (), right.data (), n);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto &samples = ch ? right : left;
                double lo = 1.e6, hi = 0;
                for (int first = rate; first < n; first += window)
                {
                    double e = 0;
                    for (int i = 0; i < window; ++i)
                    {
                        double x = samples[first + i];
                        e += x * x;
                    }
                    lo = std::min (lo, e);
                    hi = std::max (hi, e);
                }
                const auto db = [] (double e) { return 10 * std::log10 (e / (window * .5)); };
                if (!match)
                    stock[ch] = db (lo);
                else
                {
                    std::printf ("%.2f,%+d,%.3f,%.3f,%.3f\n", hz, ch ? -9 : 9, stock[ch], db (lo), db (hi));
                    ok &= db (lo) > -1 && db (hi) < 1;
                }
            }
        }
    }
    return ok;
}

// Compare a corrupt stream with one in which only the bad samples were silenced.
// Run long enough to hear both the bypassed copy and the delayed, filtered copies.
static bool badInput ()
{
    constexpr int frames = 64;
    auto s = probe (9, true);
    s.listen = Listen::mix;
    s.mix = .30;
    for (auto &part : s.parts)
    {
        part.enabled = true;
        part.low = 140;
        part.high = 12000;
    }
    for (bool bypass : {false, true})
    {
        RackDouble actual;
        RackDouble expected;
        actual.prepare (rate);
        expected.prepare (rate);
        s.bypass = bypass;
        for (int block = 0; block < 160; ++block)
        {
            if (block == 6)
                s.bypass = false;
            float a[frames], b[frames], refA[frames], refB[frames];
            for (int i = 0; i < frames; ++i)
            {
                a[i] = refA[i] = float (.2 * std::sin (tau * 110 * (block * frames + i) / rate));
                b[i] = refB[i] = float (.2 * std::cos (tau * 440 * (block * frames + i) / rate));
            }
            if (block == 3)
            {
                a[3] = std::numeric_limits<float>::quiet_NaN ();
                b[5] = std::numeric_limits<float>::infinity ();
                b[6] = -b[5];
                refA[3] = refB[5] = refB[6] = 0;
            }
            actual.process (s, a, b, frames);
            expected.process (s, refA, refB, frames);
            if (!std::equal (a, a + frames, refA) || !std::equal (b, b + frames, refB))
            {
                std::fprintf (stderr, "FAIL non-finite input, initial bypass %d, block %d\n", bypass, block);
                return false;
            }
        }
    }
    std::fprintf (stderr, "PASS non-finite input matches silence in dry, wet and bypass paths.\n");
    return true;
}

static bool stress ()
{
    // Reverse travel during searches and fades. Exercise the oldest history,
    // the shortest delay and glides to and from full semitone shifts.
    for (int hz : wide::reviewRates)
    {
        RackDouble dsp;
        RackDouble reference;
        reference.prepare (hz);
        dsp.prepare (hz);
        auto s = probe (40, true);
        s.parts[1].enabled = true;
        float a[127], b[127];
        plugkit::test::AllocationGuard guard;
        for (int i = 0; i < 5 * hz; i += 127)
        {
            const int stage = i * 4 / hz;
            for (int k = 0; k < 3; ++k)
            {
                auto &part = s.parts[k];
                part.cents = (stage + k) % 2 ? -40 : 40;
                constexpr int steps[] = {0, 0, 0, -12, 12};
                part.semitones = (k ? 1 : -1) * steps[stage % 5];
                part.delayMs = (stage / 3 + k) % 2 ? 52 : 0;
                part.enabled = (stage + k) % 4 != 1;
                part.motion = stage % 3 == 0 ? 0 : 100;
                part.pan = (stage + k) % 2 ? -150 : 150;
                part.levelDb = (stage % 3) * -6.;
                part.low = stage % 2 ? 20 : 1000;
                part.high = stage % 2 ? 20000 : 1000;
                part.rate = 5;
            }
            s.aligned = stage % 4 != 3;
            s.listen = Listen::mix;
            s.mix = .30;
            s.mono = stage % 7 == 2;
            s.bypass = stage % 6 == 3;
            for (int j = 0; j < 127; ++j)
            {
                a[j] = float (.2 * std::sin (tau * 82.41 * (i + j) / hz));
                b[j] = float (.2 * std::cos (tau * 450 * (i + j) / hz));
            }
            float l[127], r[127];
            std::copy_n (a, 127, l);
            std::copy_n (b, 127, r);
            dsp.process (s, a, b, 127);
            for (int j = 0; j < 127; ++j)
                if (!std::isfinite (a[j]) || !std::isfinite (b[j]) || std::max (std::abs (a[j]), std::abs (b[j])) > 1.f)
                    return false;
            reference.process (s, l, r, 32);
            reference.process (s, l + 32, r + 32, 95);
            if (!std::equal (l, l + 127, a) || !std::equal (r, r + 127, b))
                return false;
        }
        if (guard.allocations ())
            return false;
    }
    std::fprintf (stderr, "Six-rate automation stress matched split buffers with no operator new calls.\n");
    return true;
}

static bool realtime (const char *mode, bool compare, int semitones = 0)
{
    using Clock = std::chrono::steady_clock;
    bool ok = true;
    for (int block : {32, 64, 128})
    {
        RackDouble effect;
        effect.prepare (rate);
        auto s = probe (9, compare);
        s.parts[1].enabled = true;
        s.parts[1].cents = 9;
        for (auto &part : s.parts)
            part.semitones = semitones;
        float a[128], b[128];
        double peak = 0;
        std::vector<double> elapsed (rate * 6 / block);
        plugkit::test::AllocationGuard guard;
        for (int i = 0; i < int (elapsed.size ()); ++i)
        {
            for (int j = 0; j < block; ++j)
                a[j] = b[j] = float (.25 * std::sin (tau * 440 * (i * block + j) / rate));
            const auto start = Clock::now ();
            effect.process (s, a, b, block);
            elapsed[i] = std::chrono::duration<double, std::micro> (Clock::now () - start).count ();
            for (int j = 0; j < block; ++j)
            {
                ok &= std::isfinite (a[j]) && std::isfinite (b[j]);
                peak = std::max (peak, double (std::abs (a[j])));
            }
        }
        const auto count = guard.allocations ();
        ok &= count == 0 && peak > 0;
        std::sort (elapsed.begin (), elapsed.end ());
        std::fprintf (stderr, "%s, %d frames, %zu allocations, p50 %.1f us, p99 %.1f us, max %.1f us, budget %.1f us\n",
                      mode, block, count, elapsed[elapsed.size () / 2], elapsed[elapsed.size () * 99 / 100], elapsed.back (),
                      1.e6 * block / rate);
    }
    return ok;
}

TEST_CASE ("Non-finite samples behave like silence") { CHECK (badInput ()); }
TEST_CASE ("Shifted intervals track the target pitch") { CHECK (intervalPitch ()); }
TEST_CASE ("Sustained notes stay stable") { CHECK (sustain ()); }
TEST_CASE ("Automation respects split buffers at every rate") { CHECK (stress ()); }
TEST_CASE ("The audio thread does not allocate")
{
    CHECK (realtime ("Aligned", true));
    CHECK (realtime ("Three voices at -12 st", true, -12));
    CHECK (realtime ("Three voices at +12 st", true, 12));
    CHECK (realtime ("Player Stock", false));
}
