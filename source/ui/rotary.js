const clampUnit = value => Math.max(0, Math.min(1, value));
const decimalNumber = /^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:e[+-]?\d+)?$/i;

// Pixels of vertical travel for the full range. Shift divides the speed by fineFactor.
export const dragPixels = 200;
export const fineFactor = 10;
// How long a knob moved from outside (MIDI, automation) shows its value.
export const valueHoldMs = 1500;

// Standard plugin knob:
// - drag up = more, down = less (vertical only), and the drag keeps going when the
//   pointer leaves the knob or the window (pointer capture)
// - Shift while dragging = fine adjustment, can be pressed or released mid-drag
// - double-click (or Option/Alt-click) resets to the default
// - arrow keys, Page Up/Down, Home/End when focused; Shift + arrows = fine
// - double-click the value text to type a value: in the readout's own units ("2.5 s",
//   "40 ms", "800 Hz") where the plugin describes the knob, else as a plain number
//
// `format`, if given, turns the knob position (0..1) into its readout, or a promise of it
// (the plugin describes the knob in real units). An empty result falls back to the
// plain readout. Call control.refresh() when a control it depends on moves.
//
// `parse`, if given, turns typed text into a knob position (0..1), or a promise of it: -1
// for text that matches nothing, nothing at all for "not mine, read it as a plain number".
//
// `snaps`, if given, says whether a stepped knob is stepping right now: Clock stops
// snapping to its steps while Smooth is on. It defaults to always.
//
// The knob is a plain element with role="slider". There is no native <input type="range">
// underneath, so the browser's own slider handling can't fight the drag.
export function createRotaryControl(id, state, defaultNormalised, valueLabels = [], format = undefined, snaps = () => true, parse = undefined) {
  const control = document.createElement("div");
  const name = document.createElement("label");
  const dial = document.createElement("div");
  const value = document.createElement("button");
  const entry = document.createElement("input");
  control.className = "control";
  name.htmlFor = id;
  dial.className = "dial";
  dial.id = id;
  dial.tabIndex = 0;
  dial.setAttribute("role", "slider");
  dial.setAttribute("aria-valuemin", "0");
  dial.setAttribute("aria-valuemax", "1");
  dial.setAttribute("aria-disabled", "true");
  dial.title = "Drag up or down. Shift-drag for fine adjustment. Double-click to reset.";
  value.className = "rotary-value";
  value.type = "button";
  value.disabled = true;

  entry.className = "rotary-entry";
  entry.type = "text";
  entry.inputMode = parse ? "text" : "decimal";
  entry.hidden = true;
  control.append(dial, name, value, entry);

  let ready = false;
  let entryTicket = 0;   // which box (and which Enter in it) a reply from `parse` is for
  const stepCount = valueLabels.length > 1 ? valueLabels.length - 1 : 0;
  // Stepped knobs take typing only where the plugin reads the text (Clock: a rate, landing on
  // the nearest step unless Smooth is on).
  if (!stepCount || parse) value.title = parse ? "Double-click to type a value, in these units or others (2.5 s, 40 ms, 800 Hz)" : "Double-click to enter a value";
  // Scale ticks round the knob: one per step for a short stepped list (Clock), else ten
  // divisions. The stylesheet draws them from this angle.
  dial.style.setProperty("--tick", `${270 / (stepCount && stepCount <= 12 ? stepCount : 10)}deg`);

  let formatTicket = 0;
  // Steps when the knob is stepped and stepping now; 0 = continuous.
  const steps = () => (stepCount && snaps() ? stepCount : 0);
  const snap = normalised => (steps() ? Math.round(normalised * stepCount) / stepCount : normalised);

  function displayText(normalised) {
    if (stepCount) return valueLabels[Math.round(normalised * stepCount)];
    const { label } = state.properties;
    return `${state.getScaledValue().toFixed(1)} ${label}`.trim();
  }

  function render() {
    const { name: parameterName, label, start, end } = state.properties;
    const raw = state.getNormalisedValue();
    if (!parameterName || !Number.isFinite(raw) || end <= start) return;
    // Stepped knobs point at the step their label names, never between steps.
    const normalised = snap(raw);

    ready = true;
    name.textContent = parameterName;
    entry.setAttribute("aria-label", `${parameterName} (${start} to ${end} ${label})`);
    dial.setAttribute("aria-label", parameterName);
    dial.removeAttribute("aria-disabled");
    dial.setAttribute("aria-valuenow", String(normalised));
    value.disabled = false;
    dial.style.setProperty("--angle", `${-135 + 270 * normalised}deg`);
    const plain = displayText(normalised);
    if (!format) {
      show(plain);
      return;
    }
    // Keep the last readout until the new one arrives; only the latest request counts.
    if (!value.textContent) show(plain);
    const ticket = ++formatTicket;
    Promise.resolve(format(normalised)).then(
      text => { if (ticket === formatTicket) show(text || plain); },
      () => { if (ticket === formatTicket) show(plain); });
  }

  function show(text) {
    value.textContent = text;
    dial.setAttribute("aria-valuetext", text);
  }

  function setWithGesture(normalised) {
    state.sliderDragStarted();
    state.setNormalisedValue(clampUnit(normalised));
    state.sliderDragEnded();
    render();
  }

  function reset() {
    if (ready) setWithGesture(defaultNormalised);
  }

  let drag;
  dial.addEventListener("pointerdown", event => {
    if (event.button !== 0 || drag || !ready) return;
    event.preventDefault();
    dial.focus();
    if (event.altKey) {
      reset();
      return;
    }
    dial.setPointerCapture(event.pointerId);
    drag = { id: event.pointerId, y: event.clientY, normalised: state.getNormalisedValue(), active: false };
  });

  dial.addEventListener("pointermove", event => {
    if (drag?.id !== event.pointerId) return;
    const delta = drag.y - event.clientY; // screen y grows downwards, so up = more
    if (delta === 0) return;
    drag.y = event.clientY;
    // Keep the unsnapped position so stepped knobs still move on slow drags.
    drag.normalised = clampUnit(drag.normalised + delta / (dragPixels * (event.shiftKey ? fineFactor : 1)));
    if (!drag.active) {
      state.sliderDragStarted();
      drag.active = true;
    }
    // A stepping knob only ever sends whole steps, so the host never holds an in-between
    // value that Smooth would later reveal.
    state.setNormalisedValue(snap(drag.normalised));
    render();
  });

  for (const type of ["pointerup", "pointercancel", "lostpointercapture"]) {
    dial.addEventListener(type, event => {
      if (drag?.id !== event.pointerId) return;
      if (drag.active) state.sliderDragEnded();
      drag = undefined;
    });
  }

  dial.addEventListener("dblclick", event => {
    event.preventDefault();
    reset();
  });

  dial.addEventListener("keydown", event => {
    if (!ready) return;
    const step = steps() ? 1 / stepCount : event.shiftKey ? 0.001 : 0.01;
    const current = state.getNormalisedValue();
    const keys = {
      ArrowUp: current + step,
      ArrowRight: current + step,
      ArrowDown: current - step,
      ArrowLeft: current - step,
      PageUp: current + (steps() ? step : 0.1),
      PageDown: current - (steps() ? step : 0.1),
      Home: 0,
      End: 1,
    };
    if (!(event.key in keys)) return;
    event.preventDefault();
    setWithGesture(keys[event.key]);
  });

  function openEntry() {
    if (stepCount && !parse) return; // stepped knobs: drag, arrows or double-click the knob
    if (value.disabled || !entry.hidden) return;
    ++entryTicket;   // a reply still on its way from an earlier box doesn't count
    // Start from what the readout says, so the units are there to edit.
    entry.value = parse && value.textContent ? value.textContent.replace(/^~/, "") : String(state.getScaledValue());
    entry.removeAttribute("aria-invalid");
    value.hidden = true;
    entry.hidden = false;
    entry.focus();
    entry.select();
  }

  function closeEntry(restoreFocus) {
    if (entry.hidden) return;
    ++entryTicket;
    value.hidden = false;
    entry.hidden = true;
    if (restoreFocus) value.focus();
  }

  value.addEventListener("dblclick", openEntry);
  value.addEventListener("click", event => {
    if (event.altKey) reset();
    else if (event.detail === 0) openEntry();
  });
  entry.addEventListener("blur", () => closeEntry(false));
  entry.addEventListener("input", () => entry.removeAttribute("aria-invalid"));
  entry.addEventListener("keydown", async event => {
    if (event.key === "Escape") {
      event.preventDefault();
      closeEntry(true);
      return;
    }
    if (event.key !== "Enter") return;
    event.preventDefault();
    const text = entry.value.trim();
    if (parse) {
      const ticket = ++entryTicket;
      let position;
      try {
        position = await parse(text);
      } catch {
        position = -1;
      }
      if (ticket !== entryTicket || entry.hidden) return;
      if (typeof position === "number" && position >= 0) {
        setWithGesture(snap(position));
        closeEntry(true);
        return;
      }
      if (typeof position === "number") {
        entry.setAttribute("aria-invalid", "true");
        return;
      }
    }
    // A plain number on the parameter's own scale; its unit may follow ("40 %").
    const { start, end, skew, label } = state.properties;
    const plain = label && text.toLowerCase().endsWith(label.toLowerCase()) ? text.slice(0, -label.length).trim() : text;
    const number = Number(plain);
    if (!decimalNumber.test(plain) || !Number.isFinite(number)) {
      entry.setAttribute("aria-invalid", "true");
      return;
    }

    const fraction = clampUnit((number - start) / (end - start));
    setWithGesture(Math.pow(fraction, skew));
    closeEntry(true);
  });

  // Moved from outside the window (MIDI, automation, the host): show the value in place of
  // the name for a moment, as a drag does, then go back to the name.
  let lastOutside = null;
  let showingUntil = 0;
  function flashValue() {
    const raw = state.getNormalisedValue();
    const moved = lastOutside !== null && Math.abs(raw - lastOutside) > 1e-6;
    lastOutside = raw;
    if (!ready || !moved) return;
    control.setAttribute("data-live-value", "true");
    showingUntil = performance.now() + valueHoldMs;
    setTimeout(() => {
      if (performance.now() >= showingUntil) control.setAttribute("data-live-value", "false");
    }, valueHoldMs + 20);
  }

  state.propertiesChangedEvent.addListener(render);
  state.valueChangedEvent.addListener(() => {
    render();
    flashValue();
  });
  render();
  control.refresh = render;
  return control;
}
