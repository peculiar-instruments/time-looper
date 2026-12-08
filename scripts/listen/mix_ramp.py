#!/usr/bin/env python3
"""Build listening files that bring an effect in gradually over its dry signal.

Engine-agnostic: give it the dry source and a wet-only render of the same
source (same sample rate, same start), and it writes:

  <out>_ramp.wav   dry alone, wet rolled in to the target mix, held, then wet only
  <out>_steps.wav  the same phrase at fixed wet levels (default 0, 10, 20, 35, 50 %)
  <out>_ab.wav     dry, then dry+wet at target, loudness-matched so louder != better

Standard library only. Reads 16/24/32-bit PCM WAV and 32-bit float WAV,
mono or stereo. Writes 24-bit PCM stereo at the input rate.

Example:
  python3 scripts/listen/mix_ramp.py refs/piano_chords.wav Builds/render/piano_chords_wet.wav \
      --mix 0.3 --out Builds/listening/piano_chords
"""

import argparse
import array
import math
import os
import struct
import sys
import wave


def read_wav(path):
    """Return (rate, [left, right]) as lists of floats in -1..1."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        sys.exit(f"{path}: not a RIFF/WAVE file")
    pos, fmt, frames = 12, None, None
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            tag, ch, rate, _, _, bits = struct.unpack("<HHIIHH", body[:16])
            if tag == 0xFFFE and len(body) >= 26:  # WAVE_FORMAT_EXTENSIBLE
                tag = struct.unpack("<H", body[24:26])[0]
            fmt = (tag, ch, rate, bits)
        elif cid == b"data":
            frames = body
        pos += 8 + size + (size & 1)
    if fmt is None or frames is None:
        sys.exit(f"{path}: missing fmt or data chunk")
    tag, ch, rate, bits = fmt
    if ch not in (1, 2):
        sys.exit(f"{path}: {ch} channels, expected mono or stereo")
    if tag == 3 and bits == 32:
        s = array.array("f", frames[: len(frames) // 4 * 4]).tolist()
    elif tag == 1 and bits == 16:
        s = [v / 32768.0 for v in array.array("h", frames[: len(frames) // 2 * 2])]
    elif tag == 1 and bits == 32:
        s = [v / 2147483648.0 for v in array.array("i", frames[: len(frames) // 4 * 4])]
    elif tag == 1 and bits == 24:
        n = len(frames) // 3
        s = [int.from_bytes(frames[3 * i:3 * i + 3], "little", signed=True) / 8388608.0 for i in range(n)]
    else:
        sys.exit(f"{path}: unsupported format (tag {tag}, {bits} bit)")
    if sys.byteorder != "little" and bits != 24:
        sys.exit("big-endian hosts are not supported")
    left, right = (s[0::2], s[1::2]) if ch == 2 else (s, s)
    return rate, [left, right]


def write_wav(path, rate, chans):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    out = bytearray()
    clipped = 0
    for l, r in zip(*chans):
        for v in (l, r):
            if v > 1.0 or v < -1.0:
                clipped += 1
                v = max(-1.0, min(1.0, v))
            out += int(round(v * 8388607.0)).to_bytes(3, "little", signed=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(3)
        w.setframerate(rate)
        w.writeframes(bytes(out))
    note = f" ({clipped} samples clipped, lower --mix or the render level)" if clipped else ""
    print(f"wrote {path}{note}")


def pad(ch, n):
    return [c + [0.0] * (n - len(c)) for c in ch]


def rms(chans):
    n = sum(len(c) for c in chans)
    return math.sqrt(sum(v * v for c in chans for v in c) / n) if n else 0.0


def mix(dry, wet, gains):
    """gains: per-sample wet gain list. Dry stays at unity: the effect is added, the reference is untouched."""
    return [[d + g * w for d, w, g in zip(dc, wc, gains)] for dc, wc in zip(dry, wet)]


def silence(rate, seconds):
    n = int(rate * seconds)
    return [[0.0] * n, [0.0] * n]


def cat(*parts):
    return [sum((p[i] for p in parts), []) for i in range(2)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dry", help="dry source WAV")
    ap.add_argument("wet", help="wet-only render of the same source WAV")
    ap.add_argument("--out", required=True, help="output path prefix, e.g. Builds/listening/piano")
    ap.add_argument("--mix", type=float, default=0.3, help="target wet gain added to the dry, 0..1 (default 0.3)")
    ap.add_argument("--steps", default="0,0.1,0.2,0.35,0.5", help="wet levels for the steps file")
    ap.add_argument("--gap", type=float, default=1.0, help="seconds of silence between sections (default 1)")
    args = ap.parse_args()

    rate_d, dry = read_wav(args.dry)
    rate_w, wet = read_wav(args.wet)
    if rate_d != rate_w:
        sys.exit(f"sample rates differ: dry {rate_d}, wet {rate_w}. Render the wet at the dry rate.")
    rate = rate_d
    n = max(len(dry[0]), len(wet[0]))  # wet usually has a longer tail
    dry, wet = pad(dry, n), pad(wet, n)
    gap = silence(rate, args.gap)

    # Ramp: dry alone, then the same phrase with wet rising 0 -> mix over its length,
    # then held at mix, then wet only.
    ramp_gains = [args.mix * i / max(1, n - 1) for i in range(n)]
    ramp = cat(dry, gap, mix(dry, wet, ramp_gains), gap, mix(dry, wet, [args.mix] * n), gap, wet)
    write_wav(args.out + "_ramp.wav", rate, ramp)

    # Steps: the phrase at each fixed wet level.
    parts = []
    for s in (float(x) for x in args.steps.split(",")):
        parts += [mix(dry, wet, [s] * n), gap]
    write_wav(args.out + "_steps.wav", rate, cat(*parts))

    # A/B: dry, then dry+wet, scaled to the same RMS as the dry.
    mixed = mix(dry, wet, [args.mix] * n)
    r_dry, r_mix = rms(dry), rms(mixed)
    k = r_dry / r_mix if r_mix > 0 else 1.0
    mixed = [[v * k for v in c] for c in mixed]
    write_wav(args.out + "_ab.wav", rate, cat(dry, gap, mixed))
    print(f"A/B: mixed scaled by {20 * math.log10(k):+.2f} dB to match the dry RMS")


if __name__ == "__main__":
    main()
