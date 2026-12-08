const clampUnit = value => Math.max(0, Math.min(1, value));
const decimalNumber = /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i;

export function createRotaryControl(id, state, defaultNormalised) {
  const control = document.createElement("div");
  const name = document.createElement("label");
  const dial = document.createElement("div");
  const slider = document.createElement("input");
  const value = document.createElement("button");
  const entry = document.createElement("input");
  control.className = "control";
  name.htmlFor = id;
  dial.className = "dial";
  slider.id = id;
  slider.type = "range";
  slider.min = "0";
  slider.max = "1";
  slider.step = "0.001";
  slider.disabled = true;
  value.className = "rotary-value";
  value.type = "button";
  value.disabled = true;
  value.title = "Double-click to enter a value";
  slider.title = "Shift-drag for fine adjustment. Option-click to reset.";
  entry.className = "rotary-entry";
  entry.type = "text";
  entry.inputMode = "decimal";
  entry.hidden = true;
  dial.append(slider);
  control.append(dial, name, value, entry);

  function render() {
    const { name: parameterName, label, start, end } = state.properties;
    const normalised = state.getNormalisedValue();
    if (!parameterName || !Number.isFinite(normalised) || end <= start) return;

    name.textContent = parameterName;
    entry.setAttribute("aria-label", `${parameterName} (${start} to ${end} ${label})`);
    slider.value = normalised;
    slider.disabled = value.disabled = false;
    const display = `${state.getScaledValue().toFixed(1)} ${label}`.trim();
    dial.style.setProperty("--angle", `${-135 + 270 * normalised}deg`);
    value.textContent = display;
    slider.setAttribute("aria-valuetext", display);
  }

  function setWithGesture(normalised) {
    state.sliderDragStarted();
    state.setNormalisedValue(normalised);
    state.sliderDragEnded();
    render();
  }

  let drag;
  slider.addEventListener("pointerdown", event => {
    if (event.button !== 0 || drag || slider.disabled) return;
    event.preventDefault();
    slider.focus();
    if (event.altKey) {
      setWithGesture(defaultNormalised);
      return;
    }
    slider.setPointerCapture(event.pointerId);
    drag = { id: event.pointerId, x: event.clientX, normalised: state.getNormalisedValue(), active: false };
  });

  slider.addEventListener("pointermove", event => {
    if (drag?.id !== event.pointerId) return;
    const delta = event.clientX - drag.x;
    if (delta === 0) return;
    drag.x = event.clientX;
    drag.normalised = clampUnit(drag.normalised + delta / (event.shiftKey ? 2000 : 200));
    if (!drag.active) {
      state.sliderDragStarted();
      drag.active = true;
    }
    state.setNormalisedValue(drag.normalised);
    render();
  });

  for (const type of ["pointerup", "pointercancel", "lostpointercapture"]) {
    slider.addEventListener(type, event => {
      if (drag?.id !== event.pointerId) return;
      if (drag.active) state.sliderDragEnded();
      drag = undefined;
    });
  }

  // The native range input still handles keyboard and assistive-technology changes.
  slider.addEventListener("input", () => setWithGesture(slider.valueAsNumber));

  function openEntry() {
    if (value.disabled || !entry.hidden) return;
    entry.value = String(state.getScaledValue());
    entry.removeAttribute("aria-invalid");
    value.hidden = true;
    entry.hidden = false;
    entry.focus();
    entry.select();
  }

  function closeEntry(restoreFocus) {
    if (entry.hidden) return;
    value.hidden = false;
    entry.hidden = true;
    if (restoreFocus) value.focus();
  }

  value.addEventListener("dblclick", openEntry);
  value.addEventListener("click", event => {
    if (event.altKey) setWithGesture(defaultNormalised);
    else if (event.detail === 0) openEntry();
  });
  entry.addEventListener("blur", () => closeEntry(false));
  entry.addEventListener("input", () => entry.removeAttribute("aria-invalid"));
  entry.addEventListener("keydown", event => {
    if (event.key === "Escape") {
      event.preventDefault();
      closeEntry(true);
      return;
    }
    if (event.key !== "Enter") return;
    event.preventDefault();
    const text = entry.value.trim();
    const number = Number(text);
    if (!decimalNumber.test(text) || !Number.isFinite(number)) {
      entry.setAttribute("aria-invalid", "true");
      return;
    }

    const { start, end, skew } = state.properties;
    const fraction = clampUnit((number - start) / (end - start));
    setWithGesture(Math.pow(fraction, skew));
    closeEntry(true);
  });

  state.propertiesChangedEvent.addListener(render);
  state.valueChangedEvent.addListener(render);
  render();
  return control;
}
