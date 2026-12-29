#pragma once
#include "FactoryPresets.h"

static auto factoryBank ()
{
    return PresetLibrary::bundledFactoryPresets (
        {FactoryPresets::namedResourceListSize, FactoryPresets::namedResourceList, FactoryPresets::originalFilenames,
         FactoryPresets::getNamedResource},
        ".wide1preset",
        {
            {"Doubles", "Rack Double", "Turn Width, then check the two arrival times with Spread."},
            {"Doubles", "Tight Lead", "Keep consonants close and take the lows out of the doubles."},
            {"Doubles", "Chorus Air", "Turn Detune down to zero while Motion keeps moving."},
            {"Layers", "Vocal Triple", "Hold S and move the center double from 18 ms. Release S to bring the sides back."},
            {"Layers", "Octave Under", "A dark center octave under two tight doubles. Try C Tone and Motion."},
            {"Layers", "Split Amps", "Tight left and slower Rack right. Select each voice, then move L+R together."},
            {"Pitch", "Glass Fifths", "Both voices start at +7 st. Try +12 st on Pitch, then turn its level ring."},
            {"Pitch", "Low Double", "The center octave alone. Select L+R and click Pitch power to bring back the sides."},
            {"Pitch", "Harmony Return", "Hover over Mixed on Pitch for +7 and +12 st. Turn Pitch to match both and Undo to restore the harmony."},
        });
}
