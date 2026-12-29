# Glossary

See Plugkit’s GLOSSARY.md at the revision in `plugkit.conf` for shared terms.

- **Voice** means one processed copy of the input. The dry signal is separate from all three voices.
- **L+R** edits the left and right voices together. Selecting the pair preserves existing differences until a control is edited.
- **Mixed** indicates that the two selected voices have different settings for a control.
- **Width** sets the underlying stereo positions of the side voices. Each has an independent pan offset.
- **Delay** gives the average time of the pair. **Spread** adds time on the left and subtracts it on the right, limited by the available delay range.
- **Pitch** sets whole semitones. **Detune** sets fine pitch in cents.
- **Motion** varies pitch around the detuned value. **Rate** sets its speed in Hz.
- **Mix** sets the blend of dry input and processed voices. At 30% both paths have unity gain before individual voice levels and output trim.
