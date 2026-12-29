# wide1

A three-voice stereo doubler and pitch shifter for guitars, vocals and other mono or stereo sources. Built with [Plugkit](https://github.com/Patrick-M-Bourget/plugkit) and JUCE. Both input layouts produce stereo output. The plugin reports zero samples of latency. Each voice has its own audible delay.

## Start with Rack Double

The dry lead stays in the center. The left and right doubles start at +9 and −9 cents, with delays of 16 and 10 ms. Turn **Width** to move the doubles, **Detune** to change their pitch offset and **Mix** in Out to blend them with the lead.

- Select **L+R** to edit the pair together or choose a single voice. Drag a node horizontally to pan and vertically to adjust level. Hold Option or Alt to adjust delay vertically.
- Use **Pitch** for semitones, its face button for voice power and its ring for level. **Low Double** isolates the center octave. **Octave Under** keeps the sides.
- Choose **Tight**, **Rack** or **Chorus** for the selected voices. The Motion ring adjusts Rate. The Delay ring adjusts Spread for the pair.

## Repository

- [Engine](engine/include/wide1) contains the JUCE-free voice processing and aligned pitch taps.
- [Plugin shell](plugin) connects the processor, parameters and editor to Plugkit’s session, controls and footer.
- [Factory presets](presets/factory) hold all nine sounds. Plugkit bundles the files and applies the display order and hints in [VoicePresets.h](plugin/VoicePresets.h).
- [Tests](tests) cover the DSP, sustained chords, session and preset recall, editor, wrapper routing and CLAP parameter text. They require no recordings.

## Building and checking

CMake 3.28 or newer fetches the dependencies pinned by this project. For a local build with Ninja, run the following from the repository root.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DWIDE1_LTO=OFF
cmake --build build --parallel
ctest --test-dir build -C Release --output-on-failure
```

For the same checks as CI on macOS or Windows (Git Bash), use the [Plugkit revision](plugkit.conf) pinned by the project. Set `PLUGKIT` to that checkout and run the following.

```sh
"$PLUGKIT/scripts/check.sh" docs
"$PLUGKIT/scripts/check.sh" build
"$PLUGKIT/scripts/check.sh" test
"$PLUGKIT/scripts/check.sh" validate
```

The template builds VST3, CLAP, AAX and Standalone, plus AU on macOS. AAX distribution requires separate signing. Keep the host identity stable across builds (`com.pbourget.wide1`, manufacturer `Pmbg`, plugin `Wd01`).
