#include "ChordChecks.h"
#include "TemporaryProcessor.h"
#include <plugkit/test/EditorHarness.h>

TEST_CASE ("The editor opens with the factory bank and stereo output")
{
    harness::OpenEditor<host::TemporaryProcessor> host;
    auto& processor = host.processor;
    CHECK (processor.getLatencySamples() == 0);
    CHECK (processor.getTailLengthSeconds() == .15);
    auto& view = dynamic_cast<Editor&> (*host.editor);
    CHECK (view.bottom.hasInput());
    CHECK (view.bottom.getBottom() <= view.helpStrip().getY());
    harness::writeSnapshot (view, "wide1");
    const auto bank = processor.session.presetLibrary().factoryPresets();
    REQUIRE (bank.size() == 9);
    REQUIRE (bank.front().name == "Rack Double");
    CHECK (File (WIDE1_FACTORY_PRESETS).getNumberOfChildFiles (File::findFiles, "*.wide1preset") == int (bank.size()));
    for (const auto& item : bank)
    {
        CAPTURE (item.name.toStdString());
        REQUIRE (processor.session.loadPreset (item.preset, item.name));
        CHECK (view.panel.field.selected == int (item.preset["editTarget"]));
        for (const auto* id : {"mix", "motion_rate", "timing_spread", "width", "detune"})
        {
            CAPTURE (id);
            const auto expected = item.preset.getChildWithProperty ("id", id);
            REQUIRE (expected.isValid());
            CHECK (std::abs (host.value (id) - float (expected["value"])) < .001f);
        }
    }
}

TEST_CASE ("Session recall restores independent pans and pitch")
{
    ScopedJuceInitialiser_GUI gui;
    host::TemporaryProcessor source, restored;
    source.set ("left_pan", -37);
    source.set ("right_st", 7);
    source.set ("center_st", -12);
    MemoryBlock state;
    source.getStateInformation (state);
    REQUIRE (state.getSize() > 0);
    restored.setStateInformation (state.getData(), int (state.getSize()));
    for (const auto* id : {"left_pan", "right_st", "center_st"})
        CHECK (plainValue (restored.parameter (id)) == plainValue (source.parameter (id)));
}

TEST_CASE ("Rack Double keeps sustained chords stable in stereo and mono")
{
    ScopedJuceInitialiser_GUI gui;
    host::TemporaryProcessor processor;
    auto layout = processor.getBusesLayout();
    layout.inputBuses.set (0, AudioChannelSet::mono());
    REQUIRE (processor.setBusesLayout (layout));
    REQUIRE (wide::checkChords (processor));
}

TEST_CASE ("Voice automation text round-trips at fractional host values")
{
    ScopedJuceInitialiser_GUI gui;
    host::TemporaryProcessor processor;
    // Include 39/83, where converting through normalized floats changed the last digit.
    for (int target : {Left, Center, Right})
        for (const auto* key : {"low", "high", "rate"})
        {
            auto& param = processor.parameter (vid (target, key));
            for (int i = 0; i <= 83; ++i)
            {
                const auto text = param.getText (float (i) / 83, 128);
                INFO (param.getName (100).toStdString() << " at " << i << "/83");
                REQUIRE (param.getText (param.getValueForText (text), 128) == text);
            }
        }
}
