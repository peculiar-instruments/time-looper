import { getSliderState, getToggleState } from "./index.js";
import { loopModifyText } from "./loopModify.js";
import { createRotaryControl } from "./rotary.js";
import { createSwitchControl } from "./switch.js";
import { createToggleControl } from "./toggle.js";

// Which panel each control sits in. Anything unknown lands in "Output".
const panels = {
  proto_wet_mode: "wet", proto_wet_time: "wet", proto_wet_modify: "wet", proto_wet_freeze: "wet",
  proto_loop_mode: "loop", proto_loop_on: "loop", proto_loop_length: "loop", proto_loop_modify: "loop",
  proto_clock: "global", proto_routing: "global", proto_mix: "global",
};

const place = (id, element) =>
  document.querySelector(`#${panels[id] ?? "global"} .controls`).append(element);

// The loop Modify readout says what the knob does in the current Loop Mode.
const loopMode = getSliderState("proto_loop_mode");
const loopModeIndex = () => Math.round(loopMode.getNormalisedValue() * 2);
const formats = {
  proto_loop_modify: normalised => loopModifyText(loopModeIndex(), normalised),
};

const data = window.__JUCE__.initialisationData;
for (const { id, defaultNormalised, valueLabels } of data.rotaryParameters ?? []) {
  const labels = valueLabels ?? [];
  // Three-position stepped controls are the pedal's front-panel toggles: draw them as switches.
  if (labels.length === 3) {
    place(id, createSwitchControl(id, getSliderState(id), labels));
    continue;
  }
  const control = createRotaryControl(id, getSliderState(id), defaultNormalised, labels, formats[id]);
  if (formats[id]) loopMode.valueChangedEvent.addListener(() => control.refresh());
  place(id, control);
}
for (const id of data.toggleParameters ?? [])
  place(id, createToggleControl(id, getToggleState(id)));
