# Changelog

## 1.0.0 (2026-12-13)

First release. Time Looper behaves like the reference pedal (docs/BEHAVIOUR.md):

- **Clock:** 11 steps from 2 to 64 kHz (or a smooth sweep), shared by everything, with the grit and aliasing of a low sample rate.
- **Wet channel:** Reverb, Delay and Slip, with Freeze.
- **Micro-looper:** always listening; Env, Tape and Stretch; overdub, Fade, No Dub, Half Loop.
- **Routing, Mix, Level Balance, Spread and Width, Ramping** on Clock and Mix, and the pedal's hidden options and dip switches.
- **MIDI:** a default CC map from the pedal's MIDI manual, MIDI learn, and Reset All (hold for a second).
- **Listening controls** (Tuning and Reverb panels) included and visible.
- Zero added latency; every setting and MIDI mapping saved with the project.

Parameter IDs are final from this release. Projects saved with the prototype IDs load with their settings.
