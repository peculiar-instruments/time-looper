import { getSliderState } from "./index.js";
import { createRotaryControl } from "./rotary.js";

const controls = document.querySelector("#controls");
for (const { id, defaultNormalised } of window.__JUCE__.initialisationData.rotaryParameters) {
  controls.append(createRotaryControl(id, getSliderState(id), defaultNormalised));
}
