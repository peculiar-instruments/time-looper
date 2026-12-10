# Controls reference

**Generated from the plugin. Don't edit by hand.** Regenerate after changing a parameter, a range or a readout:

```bash
./Builds/review/Tests "[.write-controls-doc]"
```

Where each control acts in the signal path, and what to listen for: [ARCHITECTURE.md](ARCHITECTURE.md).

Readouts are what the plugin shows under the knob, at the default settings (Clock at its top step) unless the row says otherwise. "Listening build" controls are only in the `TIMELOOPER_TUNING` build.

## Every parameter

| Control | Id | Type | Range | Default | Build |
|---|---|---|---|---|---|
| Output Gain | `output_gain` | Knob | -60 to 0 dB | 0 dB | All |
| Input Trim | `input_trim` | Knob | -24 to 12 dB | 0 dB | All |
| Mix | `proto_mix` | Knob | 0 to 100 % | 50 % | All |
| Time | `proto_wet_time` | Knob | 0 to 100 % | 50 % | All |
| Modify | `proto_wet_modify` | Knob | 0 to 100 % | 50 % | All |
| Length | `proto_loop_length` | Knob | 0 to 100 % | 60 % | All |
| Modify | `proto_loop_modify` | Knob | 0 to 100 % | 69 % | All |
| Fade | `proto_loop_fade` | Knob | 0 to 100 % | 100 % | All |
| Tone | `proto_tone` | Knob | 0 to 100 % | 100 % | All |
| Balance | `proto_level_balance` | Knob | 0 to 100 % | 50 % | All |
| Direct | `proto_direct_loop` | Knob | 0 to 100 % | 0 % | All |
| Width | `proto_stereo_width` | Knob | 0 to 100 % | 50 % | All |
| Ramp Speed | `proto_ramp_speed` | Knob | 0 to 100 % | 50 % | All |
| Ramp Shape | `proto_ramp_shape` | Knob | 0 to 100 % | 0 % | All |
| Fade Floor | `proto_tune_fade_floor` | Knob | -24 to -1 dB | -14 dB | Listening build |
| Size | `proto_tune_rv_size` | Knob | 0 to 100 % | 50 % | Listening build |
| Decay | `proto_tune_rv_decay` | Knob | 0 to 100 % | 50 % | Listening build |
| Pre-delay | `proto_tune_rv_predelay` | Knob | 0 to 100 % | 50 % | Listening build |
| Hi Cut (Tail) | `proto_tune_rv_high_cut` | Knob | 0 to 100 % | 50 % | Listening build |
| Diffusion | `proto_tune_rv_diffusion` | Knob | 0 to 100 % | 50 % | Listening build |
| Clock | `proto_clock` | Steps | 2 kHz, 3 kHz, 4 kHz, 6 kHz, 8 kHz, 12 kHz, 16 kHz, 24 kHz, 32 kHz, 48 kHz, 64 kHz | 64 kHz | All |
| Wet Mode | `proto_wet_mode` | Steps | Reverb, Delay, Slip | Reverb | All |
| Routing | `proto_routing` | Steps | Input, Both, Loop | Input | All |
| Loop Mode | `proto_loop_mode` | Steps | Env, Tape, Stretch | Tape | All |
| Spread On | `proto_spread_solo` | Steps | Wet, Both, Loop | Both | All |
| Rev Algo | `proto_tune_reverb` | Steps | 8-line, 4-line, Dattorro, Diff FDN | 8-line | Listening build |
| Type | `proto_tune_rv_type` | Steps | Pedal, Room, Chamber, Hall, Plate, Spring, Shimmer | Hall | Listening build |
| Wet | `proto_wet_on` | Switch | Off, On | On | All |
| Freeze | `proto_wet_freeze` | Switch | Off, On | Off | All |
| Loop | `proto_loop_on` | Switch | Off, On | Off | All |
| Overdub | `proto_loop_overdub` | Switch | Off, On | Off | All |
| No Dub | `proto_loop_no_dub` | Switch | Off, On | Off | All |
| Trails | `proto_trails` | Switch | Off, On | Off | All |
| Dry Kill | `proto_dry_kill` | Switch | Off, On | Off | All |
| Half Loop | `proto_loop_half` | Switch | Off, On | Off | All |
| Spread | `proto_spread` | Switch | Off, On | Off | All |
| Smooth | `proto_smooth` | Switch | Off, On | Off | All |
| Ramp Clock | `proto_ramp_clock` | Switch | Off, On | Off | All |
| Ramp Mix | `proto_ramp_mix` | Switch | Off, On | Off | All |
| Sweep Top | `proto_ramp_sweep_top` | Switch | Off, On | Off | All |
| Reset Knobs | `proto_tune_rv_reset` | Switch | Off, On | Off | Listening build |

## Readouts across each knob

The knob at 0, 25, 50, 75 and 100% of its travel.

| Control | Setting | 0% | 25% | 50% | 75% | 100% |
|---|---|---|---|---|---|---|
| Time | Reverb | ~110 ms | ~404 ms | ~1.70 s | ~5.85 s | ~22.0 s |
| Time | Reverb, Clock 2 kHz | ~3.53 s | ~12.9 s | ~54.5 s | ~187.3 s | ~703.5 s |
| Time | Delay | 1.0 ms | 49 ms | 193 ms | 432 ms | 768 ms |
| Time | Delay, Clock 2 kHz | 33 ms | 1.57 s | 6.17 s | 13.8 s | 24.6 s |
| Time | Slip | 2.0 ms | 32 ms | 122 ms | 271 ms | 480 ms |
| Time | Slip, Clock 2 kHz | 66 ms | 1.02 s | 3.89 s | 8.67 s | 15.4 s |
| Modify | Reverb | Smear 0% | Smear 25% | Smear 50% | Smear 75% | Smear 100% |
| Modify | Delay | FB 0% | FB 25% | FB 50% | FB 75% | FB hold |
| Modify | Slip | Rev +12 st | Rev +0 st | Fwd -12 st | Fwd +0 st | Fwd +12 st |
| Length | Env | Slice 4.1 ms | Slice 68 ms | Slice 259 ms | Slice 578 ms | Slice 1.02 s |
| Length | Env, Clock 2 kHz | Slice 131 ms | Slice 2.17 s | Slice 8.29 s | Slice 18.5 s | Slice 32.8 s |
| Length | Tape | 4.1 ms | 68 ms | 259 ms | 578 ms | 1.02 s |
| Length | Tape, Clock 2 kHz | 131 ms | 2.17 s | 8.29 s | 18.5 s | 32.8 s |
| Length | Stretch | Slice 4.1 ms | Slice 68 ms | Slice 259 ms | Slice 578 ms | Slice 1.02 s |
| Length | Stretch, Clock 2 kHz | Slice 131 ms | Slice 2.17 s | Slice 8.29 s | Slice 18.5 s | Slice 32.8 s |
| Modify | Env | Sens 0% | Sens 25% | Sens 50% | Sens 75% | Sens 100% |
| Modify | Tape | Tape Rev 4x | Tape Rev 1x | Tape 0.5x | Tape 1x | Tape 4x |
| Modify | Stretch | Stretch Rev none | Stretch Rev 2x | Stretch Stalled | Stretch 4x | Stretch None |
| Fade |  | -14.0 dB/pass | -8.0 dB/pass | -4.4 dB/pass | -1.9 dB/pass | No fade |
| Tone |  | 157 Hz | 691 Hz | 2.6 kHz | 9.0 kHz | Open |
| Tone | Clock 2 kHz | 5 Hz | 22 Hz | 81 Hz | 281 Hz | Open |
| Balance |  | Wet only | Loop -6 dB | Even | Wet -6 dB | Loop only |
| Direct |  | None | -12 dB | -6 dB | -2 dB | Unity |
| Ramp Speed |  | 20.0 s | 5.3 s | 1.4 s | 2.7 Hz | 10.0 Hz |
| Ramp Shape |  | Triangle | Square | Sine | Random | Smooth Random |
| Fade Floor |  | -24.0 dB/pass | -22.6 dB/pass | -18.2 dB/pass | -11.1 dB/pass | -1.0 dB/pass |
| Size |  | 18 m | 26 m | 37 m | 52 m | 74 m |
| Size | Clock 2 kHz | 590 m | 834 m | 1180 m | 1669 m | 2360 m |
| Decay |  | 852 ms | 1.21 s | 1.70 s | 2.41 s | 3.41 s |
| Decay | Clock 2 kHz | 27.3 s | 38.6 s | 54.5 s | 77.1 s | 109.1 s |
| Pre-delay |  | None | 13 ms | 26 ms | 63 ms | 100 ms |
| Pre-delay | Clock 2 kHz | None | 410 ms | 819 ms | 2.01 s | 3.20 s |
| Hi Cut (Tail) |  | 1.6 kHz | 3.0 kHz | 5.1 kHz | 8.5 kHz | 17.1 kHz |
| Hi Cut (Tail) | Clock 2 kHz | 49 Hz | 94 Hz | 159 Hz | 265 Hz | 535 Hz |
| Diffusion |  | 0% | 25% | 50% | 75% | 100% |
