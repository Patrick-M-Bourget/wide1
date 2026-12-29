#pragma once

#include <plugkit/PitchShifter.h>
#include <plugkit/Detector.h>

namespace wide
{
// Waveform-matched handoff. Share Plugkit's smoothed ratio, the
// unshifted delay history and its raised-cosine curve. No second pitch tracker.
// centre includes the DelayLine read offset.
template <bool interval> class MatchedTap
{
    static constexpr int source = interval ? 2 : 0;
    static constexpr double halfWindow = plugkit::PitchShifter::shortestWindowSeconds * .5;
    static constexpr double history = .007;
    static constexpr int points = 48;
    static constexpr int candidates = 109;
    // Include a full period of low C (65 Hz) for both kinds of shift.
    static constexpr double reach = .0055;
    static constexpr int subdivisions = 6;
    static constexpr int refinements = 2 * subdivisions + 1;
    double coarse = 0;
    double sr = 0, home = 0, offset = 0, bestJump = 0, bestScore = 0;
    int direction = 0, cursor = 0, cadence = 0, stride = 0, fade = 0, duration = 0;

    double release = 0, rise = 0, peak = 0, attackOffset = 0;
    int attackAge = 0, attackFade = 0, attackLength = 0;

    static double ramp (int remaining, int length)
    {
        const double progress = 1. - double (remaining) / length;
        return plugkit::PitchShifter::headGain (.25 + (progress - .5) * plugkit::PitchShifter::crossfadeShare);
    }

    // Crossfade independently so a pick arriving mid-splice is never ignored.
    // Aim the first few milliseconds of the attack at the nominal wet delay.
    void followAttack (double level, double step)
    {
        const bool attack = level > std::max (1.e-5, 3 * peak);
        peak = std::lerp (level, peak, level > peak ? rise : release);
        if (peak < 1.e-12)
            peak = 0;
        if (attackAge < 3 * home)
            ++attackAge;
        if (attack && attackAge > 2 * home)
        {
            attackAge = 0;
            attackOffset = std::min (home, -step * (home + .004 * sr));
            attackFade = attackLength;
        }
    }

    void compare (const plugkit::DelayLine &line, double centre)
    {
        // About 7 ms of recent history at each proposed position. Compare
        // energy as well as polarity. Prefer the original spacing on ties.
        // A narrow second pass keeps the coarse grid from detuning long notes.
        constexpr double spacing = 2. / (candidates - 1);
        double position = 2. * cursor / (candidates - 1) - 1.;
        if (cursor == candidates)
            coarse = std::abs (bestJump);
        if (cursor >= candidates)
            position = (coarse - home) / (sr * reach) + spacing * ((cursor - candidates) / double (subdivisions) - 1.);
        const double jump = -direction * (home + sr * reach * position);
        double dot = 0, energy = 0;
        for (int k = 0; k < points; ++k)
        {
            const double d = centre + offset + k * stride;
            const double a = line.read (source, d, plugkit::Interpolation::linear);
            const double b = line.read (source, std::max (1., d + jump), plugkit::Interpolation::linear);
            dot += a * b;
            energy += a * a + b * b;
        }
        const double score = 2 * dot / (energy + 1.e-12) - (interval ? .0001 : .01) * position * position;
        if (score > bestScore)
        {
            bestScore = score;
            bestJump = jump;
        }
        if (++cursor == candidates + refinements)
        {
            // A backward splice must land past the leading edge already heard.
            // Keep the first 8 ms out of reach while the pick is in history.
            if (interval && direction < 0 && attackAge < 3 * home)
            {
                const double safe = attackAge - (centre + offset) - .008 * sr;
                bestJump = std::min (bestJump, std::max (.004 * sr, safe));
            }
            fade = duration;
        }
    }

  public:
    bool attackStarted () const { return attackAge == 0; }
    static void writeSource (plugkit::DelayLine &line, float x) { line.write (source, x); }
    // Space for the oldest head, its history and stride rounding.
    static constexpr double extraSeconds = halfWindow + history + .003;
    void prepare (double rate)
    {
        *this = {};
        sr = rate;
        home = sr * halfWindow;
        attackAge = int (std::ceil (3 * home));
        release = plugkit::dynamics::pole (18., sr);
        rise = plugkit::dynamics::pole (1., sr);
        attackLength = plugkit::delaySamplesFor (.0015, sr);
        stride = std::max (1, int (std::round (sr * history / points)));
    }

    double read (const plugkit::DelayLine &line, double centre, double ratio, double level)
    {
        // Allow up to an octave plus 50 cents each way. During automation the
        // outgoing head stays within its own travel until its mix reaches zero.
        const double step = interval ? std::clamp (1. - ratio, -1.06, .52) : std::clamp (1. - ratio, -.03, .03);
        followAttack (level, step);
        // Abrupt reversals during a fade must keep both heads inside the buffer.
        offset = std::clamp (offset + step, -home, home);

        // Leave enough history to test the longest forward jump, even
        // when a glide stalls immediately after the search starts.
        const auto threshold = sr * (interval && step < 0 ? .0043 : reach + .0002);
        if (direction == 0 && std::abs (offset) >= threshold && offset * step > 0)
        {
            direction = offset > 0 ? 1 : -1;
            // A jump to older material can repeat a pick. Keep that fade short.
            // Going forward risks skipping a pick, so overlap for longer.
            const double seconds = direction > 0 ? (interval ? .004 : .020) : (interval ? .0018 : .015);
            duration = plugkit::delaySamplesFor (seconds, sr);
            bestScore = -2.;
            cursor = cadence = 0;
        }
        // Evaluate at most one candidate per sample, including refinement.
        if (direction && !fade && cadence-- == 0)
        {
            compare (line, centre);
            cadence = std::max (0, int (sr * (interval ? .0025 : history) / candidates) - 1);
        }
        const auto tap = [&] (double lag) {
            return line.read (source, centre + std::clamp (lag, -home, home), plugkit::Interpolation::linear);
        };
        double y = tap (offset);
        if (fade)
        {
            const auto mix = ramp (fade, duration);
            y = std::lerp (y, double (tap (offset + bestJump)), mix);
            if (--fade == 0)
            {
                offset += bestJump;
                direction = 0;
            }
            // Keep coherent signals at unity and limit the boost to 3 dB.
            const double similarity = std::clamp (bestScore, 0., 1.);
            y /= std::sqrt (1. - 2 * mix * (1. - mix) * (1. - similarity));
        }
        if (attackFade)
        {
            attackOffset += step;
            y = std::lerp (y, double (tap (attackOffset)), ramp (attackFade, attackLength));
            if (--attackFade == 0)
            {
                offset = attackOffset;
                fade = direction = 0;
            }
        }
        return y;
    }
};
using AlignedTap = MatchedTap<false>;
using IntervalTap = MatchedTap<true>;
} // namespace wide
