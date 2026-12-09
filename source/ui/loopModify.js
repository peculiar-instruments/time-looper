// What the loop Modify knob means in each Loop Mode, for its readout. One knob, like the
// pedal: Tape splits it into speed zones, Stretch into stretch zones, Env reads it as
// sensitivity. Keep in step with Looper.h (speeds, stretchRates, zone()).
export const tapeZones = ["Rev 4x", "Rev 2x", "Rev 1x", "Rev 0.5x", "0.5x", "1x", "2x", "4x"];
export const stretchZones = ["Rev none", "Rev 1.5x", "Rev 2x", "Rev 4x", "Stalled", "4x", "2x", "1.5x", "None"];

const zone = (normalised, count) =>
  Math.max(0, Math.min(count - 1, Math.floor(Math.max(0, Math.min(1, normalised)) * count)));

// loopModeIndex: 0 Tape, 1 Stretch, 2 Env. normalised: knob position 0..1.
export function loopModifyText(loopModeIndex, normalised) {
  if (loopModeIndex === 1) return `Stretch ${stretchZones[zone(normalised, stretchZones.length)]}`;
  if (loopModeIndex === 2) return `Sens ${Math.round(normalised * 100)}%`;
  return `Tape ${tapeZones[zone(normalised, tapeZones.length)]}`;
}
