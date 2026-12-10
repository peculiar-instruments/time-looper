import { getNativeFunction, getSliderState, getToggleState } from "./index.js";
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
  proto_wet_mode: "wet", proto_wet_time: "wet", proto_wet_modify: "wet", proto_wet_on: "wet", proto_wet_freeze: "wet",
  proto_loop_mode: "loop", proto_loop_on: "loop", proto_loop_overdub: "loop", proto_loop_fade: "loop", proto_loop_no_dub: "loop", proto_loop_length: "loop", proto_loop_modify: "loop",
  proto_routing: "wet",
  proto_clock: "clock", proto_mix: "clock", output_gain: "clock",
  // The pedal's hidden options and dip switches.
  input_trim: "options", proto_tone: "options", proto_level_balance: "options", proto_direct_loop: "options",
  proto_spread: "options", proto_stereo_width: "options", proto_spread_solo: "options",
  proto_ramp_speed: "ramping", proto_ramp_shape: "ramping", proto_ramp_clock: "ramping", proto_ramp_mix: "ramping", proto_ramp_sweep_top: "ramping",
  proto_trails: "options", proto_dry_kill: "options", proto_loop_half: "options", proto_smooth: "options",
  proto_tune_fade_floor: "tuning",
  // Listening build (issue #34): the reverb slot's picker, type and voicing, under Wet.
  proto_tune_reverb: "reverb-lab", proto_tune_rv_type: "reverb-lab", proto_tune_rv_size: "reverb-lab", proto_tune_rv_decay: "reverb-lab",
  proto_tune_rv_predelay: "reverb-lab", proto_tune_rv_damping: "reverb-lab", proto_tune_rv_diffusion: "reverb-lab",
  proto_tune_rv_mod_depth: "reverb-lab", proto_tune_rv_mod_rate: "reverb-lab",
};

// data-param lets the stylesheet size or position one control (the big Clock knob)
// without the markup naming any parameter.
const place = (id, element) => {
  element.dataset.param = id;
  document.querySelector(`#${panels[id] ?? "clock"} .controls`).append(element);
};

// On/off buttons stack in one column at the end of their panel, like a row of footswitches,
// so adding one (Overdub, No Dub) never pushes the panel wider.
const placeButton = (id, element) => {
  const controls = document.querySelector(`#${panels[id] ?? "clock"} .controls`);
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
const describe = getNativeFunction("describeParameter");
const described = ["proto_clock", "proto_wet_time", "proto_wet_modify", "proto_loop_length", "proto_loop_modify", "proto_loop_fade", "proto_tune_fade_floor",
  "proto_tone", "proto_level_balance", "proto_direct_loop", "proto_ramp_speed", "proto_ramp_shape",
  "proto_tune_rv_size", "proto_tune_rv_decay", "proto_tune_rv_predelay", "proto_tune_rv_damping", "proto_tune_rv_diffusion",
  "proto_tune_rv_mod_depth", "proto_tune_rv_mod_rate"];
const dependsOn = ["proto_clock", "proto_wet_mode", "proto_loop_mode", "proto_tune_fade_floor", "proto_tune_reverb", "proto_tune_rv_type", "proto_tune_rv_decay"].filter(id =>
  (window.__JUCE__.initialisationData.rotaryParameters ?? []).some(p => p.id === id));
const describedControls = [];

const data = window.__JUCE__.initialisationData;
const toggleIds = data.toggleParameters ?? [];
const selectorIds = ["proto_tune_reverb", "proto_tune_rv_type"];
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
  // Clock steps unless Smooth is on.
  const smooth = smoothWith && toggleIds.includes(smoothWith) ? getToggleState(smoothWith) : null;
  const snaps = smooth ? () => !smooth.getValue() : undefined;
  const control = createRotaryControl(id, getSliderState(id), defaultNormalised, labels, format, snaps);
  if (format) describedControls.push(control);
  rotaries.set(id, { control, defaultNormalised });
  place(id, control);
}
// Refresh on host or automation changes (valueChangedEvent) and on changes made in this
// window, which JUCE's slider state does not report back as events.
const refreshDescribed = () => describedControls.forEach(control => control.refresh());
for (const id of dependsOn) {
  const state = getSliderState(id);
  state.valueChangedEvent.addListener(refreshDescribed);
  const setNormalisedValue = state.setNormalisedValue.bind(state);
  state.setNormalisedValue = value => {
    setNormalisedValue(value);
    refreshDescribed();
  };
}
const momentary = ["proto_loop_overdub"];
for (const id of data.toggleParameters ?? [])
  placeButton(id, createToggleControl(id, getToggleState(id), { momentary: momentary.includes(id) }));

// Half Loop halves the Length readout; Smooth changes how Clock reads and moves.
for (const id of ["proto_loop_half", "proto_smooth"].filter(id => toggleIds.includes(id))) {
  const state = getToggleState(id);
  state.valueChangedEvent.addListener(refreshDescribed);
  const setValue = state.setValue.bind(state);
  state.setValue = value => { setValue(value); refreshDescribed(); };
}

// Overdub only records while the loop plays; on with the loop off, it shows as armed.
{
  const overdub = getToggleState("proto_loop_overdub");
  const loop = getToggleState("proto_loop_on");
  const showArmed = () => {
    const button = document.getElementById("proto_loop_overdub");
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
  if (tuning && rotaries.has("proto_tune_rv_size") && functions.includes("reverbPresetList")) {
    const labelOf = id => {
      const labels = (data.rotaryParameters ?? []).find(p => p.id === id)?.valueLabels ?? [];
      return labels[Math.round(getSliderState(id).getNormalisedValue() * Math.max(1, labels.length - 1))] ?? "";
    };
    setUpReverbPresets(tuning, {
      reverbLabel: () => labelOf("proto_tune_reverb"),
      typeLabel: () => labelOf("proto_tune_rv_type"),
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

// Reset: the seven voicing knobs back to the middle, where each leaves the reverb type as it
// is, so after changing Type you hear that type's own settings. One gesture per knob, so the
// host records it and undo brings the knobs back.
{
  const knobs = ["proto_tune_rv_size", "proto_tune_rv_decay", "proto_tune_rv_predelay", "proto_tune_rv_damping",
    "proto_tune_rv_diffusion", "proto_tune_rv_mod_depth", "proto_tune_rv_mod_rate"].filter(id => rotaries.has(id));
  const panel = document.querySelector("#reverb-lab .controls");
  if (panel && knobs.length) {
    const reset = document.createElement("button");
    reset.type = "button";
    reset.className = "selector-option reverb-reset";
    reset.textContent = "Reset knobs";
    reset.title = "Set the seven knobs back to the middle: this Type's own settings";
    // Lit while held, like a footswitch; the knobs jump back as it goes down.
    const release = () => { reset.dataset.pressed = "false"; };
    reset.addEventListener("pointerdown", event => {
      if (event.button !== 0 || event.ctrlKey) return;
      reset.dataset.pressed = "true";
      resetKnobs();
    });
    reset.addEventListener("pointerup", release);
    reset.addEventListener("pointerleave", release);
    reset.addEventListener("pointercancel", release);
    // Keyboard: Space or Enter.
    reset.addEventListener("click", event => { if (event.detail === 0) resetKnobs(); });
    const resetKnobs = () => {
      for (const id of knobs) {
        const { control, defaultNormalised } = rotaries.get(id);
        const state = getSliderState(id);
        state.sliderDragStarted();
        state.setNormalisedValue(defaultNormalised ?? 0.5);
        state.sliderDragEnded();
        control.refresh();
      }
      refreshDescribed();
    };
    panel.append(reset);
  }
}

// A reverb without modulation (data.reverbsWithoutModulation) greys out Mod Depth and Mod Rate.
{
  const without = [].concat(data.reverbsWithoutModulation ?? []);
  const reverb = rotaryIds => (data.rotaryParameters ?? []).find(p => p.id === rotaryIds);
  const picker = reverb("proto_tune_reverb");
  if (picker) {
    const state = getSliderState("proto_tune_reverb");
    const labels = picker.valueLabels ?? [];
    const show = () => {
      const name = labels[Math.round(state.getNormalisedValue() * Math.max(1, labels.length - 1))];
      const off = without.includes(name);
      for (const id of ["proto_tune_rv_mod_depth", "proto_tune_rv_mod_rate"]) {
        const control = document.querySelector(`[data-param="${id}"]`);
        if (control) {
          control.dataset.unsupported = off ? "true" : "false";
          control.title = off ? `The ${name} reverb has no modulation` : "";
        }
      }
    };
    state.valueChangedEvent.addListener(show);
    const setNormalisedValue = state.setNormalisedValue.bind(state);
    state.setNormalisedValue = value => { setNormalisedValue(value); show(); };
    show();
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
