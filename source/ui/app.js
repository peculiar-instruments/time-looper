import { getNativeFunction, getSliderState, getToggleState } from "./index.js";
import { describe } from "./describe.js";
import { createRotaryControl } from "./rotary.js";
import { createSwitchControl } from "./switch.js";
import { createSelectorControl } from "./selector.js";
import { createToggleControl } from "./toggle.js";
import { createLoopDisplay } from "./display.js";
import { setUpMidiLearn } from "./midi.js";
import { setUpReverbPresets } from "./presets.js";

// macOS Force Click (pressing a trackpad down firmly, easy to do while holding Overdub)
// would open Look Up on whatever is under the pointer. Cancel it as it begins; the press
// itself still reaches the control as a normal pointer press.
for (const type of ["webkitmouseforcewillbegin", "webkitmouseforcedown"])
  document.addEventListener(type, event => event.preventDefault(), { capture: true });

// Which panel each control sits in. Anything unknown lands in the Clock column.
const panels = {
  wet_mode: "wet", wet_time: "wet", wet_modify: "wet", wet_on: "wet", wet_freeze: "wet",
  loop_mode: "loop", loop_on: "loop", loop_overdub: "loop", loop_fade: "loop", loop_no_dub: "loop", loop_length: "loop", loop_modify: "loop",
  routing: "wet",
  clock: "clock-panel", mix: "clock-panel", output_gain: "clock-panel",
  // The pedal's hidden options and dip switches.
  input_trim: "options", tone: "options", level_balance: "options", direct_loop: "options",
  spread: "options", stereo_width: "options", spread_solo: "options",
  ramp_speed: "ramping", ramp_shape: "ramping", ramp_clock: "ramping", ramp_mix: "ramping", ramp_sweep_top: "ramping",
  trails: "options", dry_kill: "options", loop_half: "options", smooth: "options", reset_all: "options",
  fade_floor: "tuning",
  // Listening build (issue #34): the reverb slot's picker, type and voicing, under Wet.
  reverb_algo: "reverb-lab", reverb_type: "reverb-lab", reverb_size: "reverb-lab", reverb_decay: "reverb-lab",
  reverb_predelay: "reverb-lab", reverb_high_cut: "reverb-lab", reverb_diffusion: "reverb-lab",
};

// data-param lets the stylesheet size or position one control (the big Clock knob)
// without the markup naming any parameter.
const place = (id, element) => {
  element.dataset.param = id;
  document.querySelector(`#${panels[id] ?? "clock-panel"} .controls`).append(element);
};

// On/off buttons stack in one column at the end of their panel, like a row of footswitches,
// so adding one (Overdub, No Dub) never pushes the panel wider.
const placeButton = (id, element) => {
  const controls = document.querySelector(`#${panels[id] ?? "clock-panel"} .controls`);
  element.dataset.param = id;
  let column = controls.querySelector(".buttons");
  if (!column) {
    column = document.createElement("div");
    column.className = "buttons";
    controls.append(column);
  }
  column.append(element);
};

// These knobs mean different things per mode, and their times follow Clock, so the plugin
// describes them in real units ("375 ms", "Fwd +7 st", "Tape 1x"). They refresh when a
// control they depend on moves.
const positionForText = getNativeFunction("positionForText");
const described = ["clock", "wet_time", "wet_modify", "loop_length", "loop_modify", "loop_fade", "fade_floor",
  "tone", "level_balance", "direct_loop", "ramp_speed", "ramp_shape",
  "reverb_size", "reverb_decay", "reverb_predelay", "reverb_high_cut", "reverb_diffusion"];
const dependsOn = ["clock", "wet_mode", "wet_time", "loop_mode", "fade_floor", "reverb_algo", "reverb_type",
  "reverb_size", "reverb_decay"].filter(id =>
  (window.__JUCE__.initialisationData.rotaryParameters ?? []).some(p => p.id === id));
const describedControls = [];

const data = window.__JUCE__.initialisationData;
const toggleIds = data.toggleParameters ?? [];
const selectorIds = ["reverb_algo", "reverb_type"];
const rotaries = new Map();   // id -> { control, defaultNormalised }
for (const { id, defaultNormalised, valueLabels, smoothWith } of data.rotaryParameters ?? []) {
  const labels = valueLabels ?? [];
  // Listening-build pickers (issue #34): a row of named buttons, any number of positions.
  if (selectorIds.includes(id)) {
    place(id, createSelectorControl(id, getSliderState(id), labels));
    continue;
  }
  // Three-position stepped controls are the pedal's front-panel toggles: draw them as switches.
  if (labels.length === 3) {
    place(id, createSwitchControl(id, getSliderState(id), labels));
    continue;
  }
  const format = described.includes(id) ? () => describe(id) : undefined;
  const parse = format ? text => positionForText(id, text) : undefined;
  // Clock steps unless Smooth is on.
  const smooth = smoothWith && toggleIds.includes(smoothWith) ? getToggleState(smoothWith) : null;
  const snaps = smooth ? () => !smooth.getValue() : undefined;
  const control = createRotaryControl(id, getSliderState(id), defaultNormalised, labels, format, snaps, parse);
  if (format) describedControls.push(control);
  rotaries.set(id, { control, defaultNormalised });
  place(id, control);
}
// Refresh on host or automation changes (valueChangedEvent) and on changes made in this
// window, which JUCE's slider state does not report back as events.
// At most once a frame, however many controls move: each refresh asks the plugin again.
let refreshQueued = false;
const refreshDescribed = () => {
  if (refreshQueued) return;
  refreshQueued = true;
  requestAnimationFrame(() => {
    refreshQueued = false;
    describedControls.forEach(control => control.refresh());
  });
};
for (const id of dependsOn) {
  const state = getSliderState(id);
  state.valueChangedEvent.addListener(refreshDescribed);
  const setNormalisedValue = state.setNormalisedValue.bind(state);
  state.setNormalisedValue = value => {
    setNormalisedValue(value);
    refreshDescribed();
  };
}
const momentary = ["loop_overdub"];
// Reset Knobs is drawn as the Reverb panel's Reset button and Reset All as a hold button in
// Options (both below), not as footswitches.
for (const id of (data.toggleParameters ?? []).filter(id => id !== "reverb_reset" && id !== "reset_all"))
  placeButton(id, createToggleControl(id, getToggleState(id), { momentary: momentary.includes(id) }));

// Half Loop halves the Length readout; Smooth changes how Clock reads and moves.
for (const id of ["loop_half", "smooth"].filter(id => toggleIds.includes(id))) {
  const state = getToggleState(id);
  state.valueChangedEvent.addListener(refreshDescribed);
  const setValue = state.setValue.bind(state);
  state.setValue = value => { setValue(value); refreshDescribed(); };
}

// Overdub only records while the loop plays; on with the loop off, it shows as armed.
{
  const overdub = getToggleState("loop_overdub");
  const loop = getToggleState("loop_on");
  const showArmed = () => {
    const button = document.getElementById("loop_overdub");
    if (button) button.dataset.armed = overdub.getValue() && !loop.getValue() ? "true" : "false";
  };
  overdub.valueChangedEvent.addListener(showArmed);
  loop.valueChangedEvent.addListener(showArmed);
  const setOverdub = overdub.setValue.bind(overdub);
  overdub.setValue = value => { setOverdub(value); showArmed(); };
  const setLoop = loop.setValue.bind(loop);
  loop.setValue = value => { setLoop(value); showArmed(); };
  showArmed();
}

// Input meter beside Input Trim: the loudest input sample since the last look, after the
// trim, with a short fall and a clip lamp that holds for a second.
if (data.inputMeter && document.querySelector('[data-param="input_trim"]')) {
  const control = document.querySelector('[data-param="input_trim"]');
  const meter = document.createElement("div");
  const bar = document.createElement("div");
  meter.className = "input-meter";
  meter.title = "Input level after the trim";
  bar.className = "input-meter-bar";
  meter.append(bar);
  control.append(meter);
  const level = getNativeFunction("inputLevel");
  let shown = 0, clipUntil = 0, waiting = false;
  setInterval(async () => {
    if (waiting) return;
    waiting = true;
    try {
      const peak = Number(await level()) || 0;
      shown = Math.max(peak, shown * 0.82);
      if (peak >= 1) clipUntil = performance.now() + 1000;
      const db = 20 * Math.log10(Math.max(shown, 1e-6));
      bar.style.height = `${Math.max(0, Math.min(100, (db + 48) / 48 * 100))}%`;
      meter.dataset.clip = performance.now() < clipUntil ? "true" : "false";
      meter.dataset.hot = db > -6 ? "true" : "false";
    } finally { waiting = false; }
  }, 33);
}

// Reverb presets (listening build): in the Tuning panel, beside Fade Floor.
{
  const tuning = document.querySelector("#tuning .controls");
  const functions = data.__juce__functions ?? [];
  if (tuning && rotaries.has("reverb_size") && functions.includes("reverbPresetList")) {
    const labelOf = id => {
      const labels = (data.rotaryParameters ?? []).find(p => p.id === id)?.valueLabels ?? [];
      return labels[Math.round(getSliderState(id).getNormalisedValue() * Math.max(1, labels.length - 1))] ?? "";
    };
    setUpReverbPresets(tuning, {
      reverbLabel: () => labelOf("reverb_algo"),
      typeLabel: () => labelOf("reverb_type"),
      afterLoad: () => refreshDescribed(),
    });
  }
}

// The prototype Tuning and Reverb panels only exist in builds with tuning knobs; those
// builds open a taller window.
{
  for (const id of ["#tuning", "#reverb-lab"]) {
    const panel = document.querySelector(id);
    if (panel && !panel.querySelector(".controls").children.length) panel.remove();
  }
  if (document.querySelector("#tuning, #reverb-lab")) document.body.classList.add("tuning-build");
}

// Hi Cut (Tail) works inside the reverb's loop, not on its output: say so on hover.
{
  const highCut = document.querySelector('[data-param="reverb_high_cut"]');
  if (highCut) highCut.title = "Highs above this frequency fade faster in the tail. Clockwise: brighter.";
}

// Reset: the five voicing knobs back to the middle, where each leaves the reverb type as it
// is. The button turns on the Reset Knobs parameter and the plugin does the reset (and turns
// it off again), so a learned MIDI button does exactly the same with the window closed.
// Right-click it for MIDI Learn, like any control.
{
  const panel = document.querySelector("#reverb-lab .controls");
  if (panel && toggleIds.includes("reverb_reset")) {
    const state = getToggleState("reverb_reset");
    const reset = document.createElement("button");
    reset.type = "button";
    reset.className = "selector-option reverb-reset";
    reset.dataset.param = "reverb_reset";
    reset.textContent = "Reset knobs";
    reset.title = "Set the five knobs back to the middle: this Type's own settings. Right-click for MIDI Learn.";
    const press = () => {
      state.setValue(true);
      // The plugin resets within 10 ms; then refresh the readouts.
      setTimeout(refreshDescribed, 60);
    };
    // Lit while held, like a footswitch; the knobs jump back as it goes down.
    const release = () => { reset.dataset.pressed = "false"; };
    reset.addEventListener("pointerdown", event => {
      if (event.button !== 0 || event.ctrlKey) return;
      reset.dataset.pressed = "true";
      press();
    });
    reset.addEventListener("pointerup", release);
    reset.addEventListener("pointerleave", release);
    reset.addEventListener("pointercancel", release);
    // Keyboard: Space or Enter.
    reset.addEventListener("click", event => { if (event.detail === 0) press(); });
    panel.append(reset);
  }
}

// Reset All: hold for a second. Holding turns the Reset All parameter on; the plugin counts
// the second itself and does the reset (and turns it off), so a held MIDI button does exactly
// the same with the window closed. The button fills while held; let go early and nothing
// happens. Right-click it for MIDI Learn, like any control.
{
  if (document.querySelector("#options .controls") && toggleIds.includes("reset_all")) {
    const state = getToggleState("reset_all");
    const holdMs = 1000;
    const button = document.createElement("button");
    button.type = "button";
    button.className = "reset-all";
    button.dataset.param = "reset_all";
    button.textContent = "Reset All";
    button.title = "Hold for a second: every control back to its default (not Output Gain or Input Trim; MIDI mappings and the loop stay). Right-click for MIDI Learn.";
    let started = 0, frame = 0;
    const show = progress => button.style.setProperty("--hold", String(progress));
    const tick = () => {
      if (!started) return;
      show(Math.min(1, (performance.now() - started) / holdMs));
      frame = requestAnimationFrame(tick);
    };
    const press = () => {
      if (started) return;
      started = performance.now();
      button.dataset.holding = "true";
      state.setValue(true);
      tick();
    };
    const release = () => {
      if (!started) return;
      started = 0;
      cancelAnimationFrame(frame);
      button.dataset.holding = "false";
      show(0);
      if (state.getValue()) state.setValue(false);   // let go before the plugin reset: nothing happens
    };
    // The plugin turns the parameter off when it has reset: flash, then refresh the readouts.
    state.valueChangedEvent.addListener(() => {
      if (state.getValue() || !started) return;
      button.dataset.done = "true";
      setTimeout(() => { button.dataset.done = "false"; }, 400);
      release();
      refreshDescribed();
    });
    button.addEventListener("pointerdown", event => {
      if (event.button !== 0 || event.ctrlKey) return;
      button.setPointerCapture?.(event.pointerId);
      press();
    });
    for (const type of ["pointerup", "pointercancel", "lostpointercapture"])
      button.addEventListener(type, release);
    button.addEventListener("keydown", event => {
      if ((event.key === " " || event.key === "Enter") && !event.repeat) { event.preventDefault(); press(); }
    });
    button.addEventListener("keyup", event => { if (event.key === " " || event.key === "Enter") release(); });
    button.addEventListener("blur", release);
    placeButton("reset_all", button);   // the last footswitch slot in Options
  }
}

// The page is drawn at a fixed design size and scaled to fit the (resizable) window.
{
  const fit = () => {
    const style = getComputedStyle(document.body);
    const width = parseFloat(style.getPropertyValue("--design-w")), height = parseFloat(style.getPropertyValue("--design-h"));
    document.documentElement.style.setProperty("--scale", String(Math.min(window.innerWidth / width, window.innerHeight / height)));
  };
  window.addEventListener("resize", fit);
  fit();
}

const field = id => document.getElementById(`status-${id}`);
createLoopDisplay(document.getElementById("scope"),
  { loop: field("loop"), tags: field("tags"), length: field("length"), wet: field("wet"), clock: field("clock") });

// Right-click any control to MIDI learn it (midi.js).
setUpMidiLearn();

// The plugin sends parameter values a frame at a time and waits for the page to have handled
// each before sending the next (WebParameterSync.h), so a burst of MIDI never piles up
// between them. The frame mark comes after the frame's values, so they have been handled.
window.__JUCE__.backend.addEventListener("timeLooperFrame", () =>
  window.__JUCE__.backend.emitEvent("timeLooperFrameHandled", {}));
