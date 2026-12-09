import { getSliderState, getToggleState } from "./index.js";
import { createRotaryControl } from "./rotary.js";
import { createToggleControl } from "./toggle.js";

// Which panel each control sits in. Anything unknown lands in "Output".
const panels = {
  proto_wet_mode: "wet", proto_wet_time: "wet", proto_wet_modify: "wet", proto_wet_freeze: "wet",
  proto_loop_on: "loop", proto_loop_length: "loop", proto_loop_speed: "loop",
  proto_loop_mode: "loop", proto_loop_stretch: "loop", proto_env_sensitivity: "loop",
  proto_clock: "global", proto_routing: "global", proto_mix: "global",
};

const place = (id, element) =>
  document.querySelector(`#${panels[id] ?? "global"} .controls`).append(element);

const data = window.__JUCE__.initialisationData;
for (const { id, defaultNormalised, valueLabels } of data.rotaryParameters ?? [])
  place(id, createRotaryControl(id, getSliderState(id), defaultNormalised, valueLabels ?? []));
for (const id of data.toggleParameters ?? [])
  place(id, createToggleControl(id, getToggleState(id)));
