import { getSliderState } from "./index.js";

const controls = document.querySelector("#controls");

for (const id of window.__JUCE__.initialisationData.__juce__sliders) {
  const state = getSliderState(id);
  const control = document.createElement("label");
  const name = document.createElement("span");
  const dial = document.createElement("span");
  const slider = document.createElement("input");
  const value = document.createElement("output");

  control.className = "control";
  control.htmlFor = id;
  dial.className = "dial";
  slider.id = id;
  slider.type = "range";
  slider.min = "0";
  slider.max = "1";
  slider.step = "0.001";
  slider.disabled = true;
  value.setAttribute("for", id);
  dial.append(slider);
  control.append(dial, name, value);
  controls.append(control);

  function render() {
    if (!state.properties.name) return;

    const normalised = state.getNormalisedValue();
    if (!Number.isFinite(normalised)) return;

    name.textContent = state.properties.name;
    slider.value = normalised;
    slider.disabled = false;
    const display = `${state.getScaledValue().toFixed(1)} ${state.properties.label}`.trim();
    dial.style.setProperty("--angle", `${-135 + 270 * normalised}deg`);
    value.textContent = display;
    slider.setAttribute("aria-valuetext", display);
  }

  let dragging = false;
  slider.addEventListener("pointerdown", () => {
    if (dragging) return;
    dragging = true;
    state.sliderDragStarted();
  });

  function endDrag() {
    if (!dragging) return;
    dragging = false;
    state.sliderDragEnded();
  }

  window.addEventListener("pointerup", endDrag);
  window.addEventListener("pointercancel", endDrag);
  slider.addEventListener("blur", endDrag);
  slider.addEventListener("input", () => {
    if (!dragging) state.sliderDragStarted();
    state.setNormalisedValue(slider.valueAsNumber);
    if (!dragging) state.sliderDragEnded();
    render();
  });

  state.propertiesChangedEvent.addListener(render);
  state.valueChangedEvent.addListener(render);
  render();
}
