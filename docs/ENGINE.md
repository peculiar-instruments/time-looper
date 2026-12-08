# Engine and capsules (proposal)

2026-12-08, draft. Agreed in outline by `stevebriggs-tech` and `thegdyne` on a call; this file turns that into something to review. Builds on the design principles (#11), the v1 behaviour list (#16) and shared tooling (#17).

## The idea

The plugin is split into two parts:

- **The engine:** everything every effect needs and nobody wants to build twice. Clock, audio in and out, bypass, parameters, presets, state, the GUI shell, build, CI and validators.
- **A capsule:** one effect's sound. Its DSP, the controls it offers, how they are laid out, and its identity.

Our pedal-style time effect and looper is **capsule one**. Later, a different effect can be dropped in as another capsule and become a different plugin without rebuilding the shell around it.

## Guardrails (read these first)

1. **v1 still delivers only the time-looper capsule.** Nothing in this document adds v1 scope. The milestones in [SPEC.md](SPEC.md) are unchanged up to the end of v1.
2. **The capsule boundary is a clean line in the code, not a framework project.** In v1 it means: DSP and the control table live under the capsule's folder, and the engine never reaches into them except through the interface below.
3. **Generalise only what a real second capsule needs.** No plugin-format abstraction, capsule marketplace, scripting, or hot-loading of compiled code. When a second capsule exists, whatever it actually needs gets added then, by spec PR.
4. **One capsule per plugin instance.** No chaining of capsules inside one instance. Chaining is post-v1 (users can already chain plugin instances in the host).
5. **Everything lives in this repo.** If it is ever split out, that is a post-v1 decision tied to #17.

## Who owns what

| Engine owns (built once) | Capsule owns |
|---|---|
| Central clock: the only timing source, counted in samples (principles in #11). Capsules read it, never keep their own | Its DSP: plain C++, no JUCE GUI or plugin headers (rule 1) |
| Audio in and out, bus layouts, input level and meter, global mix, bypass | Its control table: id, name, range, default, skew, unit, kind (continuous, switch, choice, momentary) |
| Realtime rules, zero latency (rule 10), smoothing, block-size and sample-rate invariance | Its layout: which controls go where, in a small data file the GUI reads |
| Host parameters, presets, state save and recall with schema version | Its identity: capsule id, display name, version, and (for its own build) plugin name, codes and bundle ID |
| The WebView GUI shell, which draws controls from the capsule's table and layout | Its factory presets |
| Build, tests that apply to every capsule (NaN, peak, bypass, block size, latency, tails), pluginval, auval, CI | Its own unit tests and reference WAVs |
| Format wrappers: VST3, AU, later CLAP (M1b, #3) | |

## The capsule interface (sketch)

Plain C++ in `source/engine/Capsule.h`. Names are illustrative; the shape is what is being agreed.

```cpp
struct ControlSpec { const char* id; const char* name; ControlKind kind;
                     float min, max, def, skew; const char* unit; };

struct CapsuleInfo { const char* id; const char* name; int version;
                     std::span<const ControlSpec> controls;
                     const char* layoutResource; };

class Capsule
{
public:
    virtual ~Capsule() = default;
    virtual const CapsuleInfo& info() const = 0;
    // Message thread. Allocate everything here, for the worst case.
    virtual void prepare (double sampleRate, int maxBlock, int channels) = 0;
    virtual void reset() = 0;
    // Audio thread. No allocation, locks, IO or logging.
    virtual void process (AudioView io, const ClockState& clock,
                          const ControlValues& controls) noexcept [[clang::nonblocking]] = 0;
};
```

- The engine calls `process` once per block with the clock state and the smoothed control values. One virtual call per block costs nothing measurable.
- A capsule never reports latency. Every capsule meets rule 10 (zero latency), so switching capsules never changes plugin latency.
- The time-looper capsule's existing `Params.h` table becomes its `ControlSpec` table. Rule 2 (one parameter table) still holds, per capsule.

## One loader, one build per capsule

What we want: one plugin that, when you pick a preset, loads that capsule's DSP, controls and GUI automatically, like a loader.

**The host constraint.** DAWs expect a plugin's parameter list to be fixed for its lifetime. Automation lanes, MIDI and controller mappings, Live's macro and Logic's Smart Control assignments are stored against parameter ids. Adding or removing parameters after load is not reliably supported by VST3 or AU hosts. Renaming parameters at runtime works in some hosts and not others (long-running JUCE forum threads on this, e.g. [VST3 parameter name changes don't work](https://forum.juce.com/t/vst3-parameter-name-changes-dont-work/28313)). So a loader cannot simply swap in a new parameter list.

**Proposal: both, from the same engine.**

| Build | What it is | Parameters | When |
|---|---|---|---|
| **Capsule build** (one per capsule) | The capsule shipped as its own plugin, with its own name, codes and bundle ID | The capsule's own ids and names. Stable, readable in every host | v1 ships the time-looper capsule build. This is the plugin in [SPEC.md](SPEC.md) |
| **Loader build** | One plugin that can load any capsule; choosing a preset loads the capsule's DSP, controls and GUI | A fixed bank of generic slots (`slot_01` ... `slot_NN`, plus switch slots) whose ids never change. Each capsule maps its controls onto slots. Names are refreshed where the host allows | Post-v1, once there is a second capsule to load |

How the loader behaves:

- **State** saves the capsule id, capsule version and slot values. Reopening a project reloads the same capsule.
- **Switching capsule** happens on the message thread: the new capsule is created and prepared there, then handed to the audio thread with an atomic pointer swap and a short fade (out, swap, in). The old capsule is destroyed back on the message thread. The audio thread never allocates or frees.
- **Automation** recorded against a slot drives whatever the current capsule maps to that slot. That is the price of a loader, and why the capsule builds exist for serious use.
- **GUI** reloads from the new capsule's table and layout; the shell does not change.

Why both: the capsule build is what DAWs handle best (named, stable parameters, no surprises in saved projects); the loader gives the "pick a preset, get a different effect" experience for sketching and live use. Both come from the same engine and the same capsule code, so neither costs a second implementation.

## What changes in v1

Only where code goes. No new features, no new milestones before v1 ends.

```
source/
  engine/            clock, IO, bypass, params and state, GUI shell, Capsule.h
  capsules/
    time-looper/     dsp/, Controls.h (the parameter table), layout.json, presets/
```

- Milestone 1 (in progress on #14) keeps its scope; its files move under this layout when convenient, ideally before milestone 2 adds DSP.
- The CMake build gets a small function, e.g. `add_capsule_plugin(time-looper ...)`, that produces a capsule build. The loader build target is added post-v1.
- The engine-wide tests in [SPEC.md](SPEC.md) (NaN, peak, bypass, block size, sample rate, tails, latency, RealtimeSanitizer) are written once and run against every capsule.

## After v1

| Step | Done when |
|---|---|
| Loader build | Loader plugin with fixed slots loads the time-looper capsule from a preset; state, switching fade and slot naming tested in Live, Logic and Bitwig |
| Second capsule | A second effect, chosen by both of us, ships as its own capsule build and loads in the loader. Anything the engine had to change for it is listed in its PR |
| Chaining (maybe) | Only if both agree it is needed; a separate spec PR |

## Open questions for `stevebriggs-tech`

1. **Loader approach:** fixed generic slots in a loader, plus a separate build per capsule (proposed above)? Or capsule builds only, with the loader dropped?
2. **Slot count:** how many continuous slots and switch slots should the loader expose? It can never shrink once shipped. Suggest sizing from the time-looper capsule's control count plus headroom, e.g. 32 continuous and 16 switch.
3. **Runtime names in Live:** worth a quick test on your setup of whether Live picks up renamed VST3 parameters, since that decides how readable loader automation lanes are.
4. **Capsule GUI:** is a data-driven layout (table + `layout.json`) enough, or should a capsule be allowed its own HTML panel inside the shell?
5. **Loader identity:** name and fixed identifiers for the loader build, chosen once when it is built (post-v1).
