import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { test } from "node:test";

async function importSource(path) {
  const source = await readFile(new URL(path, import.meta.url));
  return import(`data:text/javascript;base64,${source.toString("base64")}`);
}

function element(tagName) {
  return {
    tagName,
    children: [],
    events: new Map(),
    attributes: new Map(),
    capturedPointers: [],
    style: { setProperty() {} },
    dataset: {},
    hidden: false,
    append(...children) { this.children.push(...children); },
    addEventListener(type, callback) { this.events.set(type, callback); },
    setAttribute(name, value) { this.attributes.set(name, value); },
    removeAttribute(name) { this.attributes.delete(name); },
    focus() {},
    select() {},
    setPointerCapture(id) { this.capturedPointers.push(id); },
    trigger(type, properties = {}) {
      this.events.get(type)({ preventDefault() {}, ...properties });
    },
  };
}

test("rotary control sends balanced gestures and follows host automation", async () => {
  const sent = [];
  const incoming = new Map();
  globalThis.document = { createElement: element };
  globalThis.window = {
    __JUCE__: {
      initialisationData: {
        __juce__sliders: ["runtime_gain"],
        __juce__functions: [],
        __juce__toggles: [],
        __juce__comboBoxes: [],
      },
      backend: {
        addEventListener(name, callback) { incoming.set(name, callback); },
        emitEvent(name, event) { sent.push({ name, ...event }); },
      },
    },
  };

  try {
    const { getSliderState } = await importSource("../JUCE/modules/juce_gui_extra/native/typescript/webview-interop/dist/index.js");
    const { createRotaryControl } = await importSource("../source/ui/rotary.js");
    const control = createRotaryControl("runtime_gain", getSliderState("runtime_gain"), 0.75);
    const [dial, label, value, entry] = control.children;
    assert.equal(dial.tagName, "div");
    assert.equal(dial.attributes.get("role"), "slider");
    assert.deepEqual(control.children.filter(child => child.tagName === "input"), [entry]);
    assert.equal(entry.type, "text");
    const receive = incoming.get("__juce__sliderruntime_gain");
    const updateFromHost = scaled => receive({ eventType: "valueChanged", value: scaled });
    assert.equal(sent.shift().eventType, "requestInitialUpdate");

    receive({ eventType: "propertiesChanged", name: "Runtime Gain", label: "dB",
      start: -80, end: 0, interval: 0, skew: 2 });
    updateFromHost(-20);
    assert.equal(label.textContent, "Runtime Gain");
    assert.equal(value.textContent, "-20.0 dB");
    assert.equal(dial.attributes.get("aria-valuenow"), "0.5625");
    assert.equal(sent.length, 0);

    function assertGesture(expectedValue) {
      assert.deepEqual(sent.map(event => event.eventType), ["sliderDragStarted", "valueChanged", "sliderDragEnded"]);
      assert.ok(Math.abs(sent[1].value - expectedValue) < 0.000001);
      sent.length = 0;
    }

    value.trigger("dblclick");
    assert.equal(entry.value, "-20");
    entry.value = "junk";
    entry.trigger("keydown", { key: "Enter" });
    assert.equal(entry.attributes.get("aria-invalid"), "true");
    assert.equal(entry.hidden, false);
    assert.equal(sent.length, 0);

    entry.value = "-23.04";
    entry.trigger("keydown", { key: "Enter" });
    assertGesture(-23.04);
    assert.equal(entry.hidden, true);

    value.trigger("dblclick");
    entry.value = "-120";
    entry.trigger("keydown", { key: "Enter" });
    assertGesture(-80);

    value.trigger("dblclick");
    entry.value = "-12";
    updateFromHost(-40);
    assert.equal(entry.value, "-12");
    entry.trigger("keydown", { key: "Escape" });
    assert.equal(value.textContent, "-40.0 dB");
    assert.equal(sent.length, 0);

    // Option/Alt-click and double-click both reset to the default.
    dial.trigger("pointerdown", { button: 0, pointerId: 1, clientY: 50, altKey: true });
    assertGesture(Math.sqrt(0.75) * 80 - 80);
    updateFromHost(-40);
    dial.trigger("dblclick");
    assertGesture(Math.sqrt(0.75) * 80 - 80);

    // Vertical drag: up = more. Shift = 10x finer. 20 px up with Shift = +0.01.
    updateFromHost(-40);
    dial.trigger("pointerdown", { button: 0, pointerId: 2, clientY: 50 });
    dial.trigger("pointermove", { pointerId: 2, clientY: 30, clientX: 400, shiftKey: true });
    dial.trigger("pointercancel", { pointerId: 2 });
    dial.trigger("lostpointercapture", { pointerId: 2 });
    assertGesture(Math.sqrt(0.26) * 80 - 80);

    // 20 px up without Shift = +0.1. Horizontal movement is ignored.
    updateFromHost(-40);
    dial.trigger("pointerdown", { button: 0, pointerId: 3, clientY: 50, clientX: 0 });
    dial.trigger("pointermove", { pointerId: 3, clientY: 50, clientX: 300, shiftKey: false });
    assert.equal(sent.length, 0);
    dial.trigger("pointermove", { pointerId: 3, clientY: 30, clientX: 300, shiftKey: false });
    dial.trigger("pointerup", { pointerId: 3 });
    assertGesture(Math.sqrt(0.35) * 80 - 80);

    // Dragging down past the bottom clamps at the minimum, far outside the knob.
    updateFromHost(-40);
    dial.trigger("pointerdown", { button: 0, pointerId: 4, clientY: 50 });
    assert.deepEqual(dial.capturedPointers, [2, 3, 4]);
    dial.trigger("pointermove", { pointerId: 4, clientY: 5000 });
    dial.trigger("pointerup", { pointerId: 4 });
    assertGesture(-80);

    // Keyboard: arrow up = +0.01.
    updateFromHost(-40);
    dial.trigger("keydown", { key: "ArrowUp" });
    assertGesture(Math.sqrt(0.26) * 80 - 80);
  } finally {
    delete globalThis.document;
    delete globalThis.window;
  }
});

test("stepped knob points at the step its label names", async () => {
  const incoming = new Map();
  globalThis.document = { createElement: element };
  globalThis.window = {
    __JUCE__: {
      initialisationData: { __juce__sliders: ["mode"], __juce__functions: [], __juce__toggles: [], __juce__comboBoxes: [] },
      backend: { addEventListener(name, callback) { incoming.set(name, callback); }, emitEvent() {} },
    },
  };
  try {
    const { getSliderState } = await importSource("../JUCE/modules/juce_gui_extra/native/typescript/webview-interop/dist/index.js");
    const { createRotaryControl } = await importSource("../source/ui/rotary.js");
    const control = createRotaryControl("mode", getSliderState("mode"), 0, ["A", "B", "C"]);
    const [dial, , value] = control.children;
    const receive = incoming.get("__juce__slidermode");
    receive({ eventType: "propertiesChanged", name: "Mode", label: "", start: 0, end: 2, interval: 1, skew: 1 });
    receive({ eventType: "valueChanged", value: 0.8 }); // between A and B, nearer B
    assert.equal(value.textContent, "B");
    assert.equal(dial.attributes.get("aria-valuenow"), "0.5");
  } finally {
    delete globalThis.document;
    delete globalThis.window;
  }
});

test("three-way switch selects a position, steps on lever click, and follows the host", async () => {
  const sent = [];
  const incoming = new Map();
  globalThis.document = { createElement: element };
  globalThis.window = {
    __JUCE__: {
      initialisationData: { __juce__sliders: ["switch_mode"], __juce__functions: [], __juce__toggles: [], __juce__comboBoxes: [] },
      backend: {
        addEventListener(name, callback) { incoming.set(name, callback); },
        emitEvent(name, event) { sent.push({ name, ...event }); },
      },
    },
  };
  try {
    const { getSliderState } = await importSource("../JUCE/modules/juce_gui_extra/native/typescript/webview-interop/dist/index.js");
    const { createSwitchControl } = await importSource("../source/ui/switch.js");
    const control = createSwitchControl("switch_mode", getSliderState("switch_mode"), ["Reverb", "Delay", "Slip"]);
    const [name, body] = control.children;
    const [slot, names] = body.children;
    const [lever] = slot.children;
    const options = names.children;
    const receive = incoming.get("__juce__sliderswitch_mode");
    sent.length = 0;
    receive({ eventType: "propertiesChanged", name: "Wet Mode", label: "", start: 0, end: 2, interval: 1, skew: 1 });
    receive({ eventType: "valueChanged", value: 0 });
    assert.equal(name.textContent, "Wet Mode");
    assert.equal(lever.dataset.position, "0");
    assert.equal(options[0].attributes.get("aria-checked"), "true");

    const lastValue = () => {
      assert.deepEqual(sent.map(event => event.eventType), ["sliderDragStarted", "valueChanged", "sliderDragEnded"]);
      const { value } = sent[1];
      sent.length = 0;
      return value;
    };

    options[2].trigger("click");
    assert.equal(lastValue(), 2);
    assert.equal(lever.dataset.position, "2");

    lever.trigger("click");            // steps on, wrapping round to the first position
    assert.equal(lastValue(), 0);

    control.trigger("keydown", { key: "ArrowDown" });
    assert.equal(lastValue(), 1);

    receive({ eventType: "valueChanged", value: 2 });   // host automation
    assert.equal(lever.dataset.position, "2");
    assert.equal(options[2].attributes.get("aria-checked"), "true");
    assert.equal(sent.length, 0);
  } finally {
    delete globalThis.document;
    delete globalThis.window;
  }
});

test("overdub button is momentary: on while held, off when let go, every time", async () => {
  globalThis.document = { createElement: element };
  const { createToggleControl } = await importSource("../source/ui/toggle.js");
  let value = false;
  const state = {
    properties: { name: "Overdub" },
    getValue: () => value,
    setValue: v => { value = v; },
    propertiesChangedEvent: { addListener() {} },
    valueChangedEvent: { addListener() {} },
  };
  const [button] = createToggleControl("toggle_overdub", state, { momentary: true }).children;
  assert.equal(button.textContent, "Overdub");

  // Press and release twice: two separate overdubs, each on only while held.
  for (let pass = 0; pass < 2; ++pass) {
    button.trigger("pointerdown", { button: 0, pointerId: 1 });
    assert.equal(value, true);
    assert.equal(button.attributes.get("aria-pressed"), "true");
    button.trigger("pointerup");
    assert.equal(value, false);
    assert.equal(button.attributes.get("aria-pressed"), "false");
  }

  // Keyboard: held key overdubs, releasing it stops.
  button.trigger("keydown", { key: " " });
  assert.equal(value, true);
  button.trigger("keyup", { key: " " });
  assert.equal(value, false);
});

test("rotary entry takes the readout's own units when the plugin can read them", async () => {
  const sent = [];
  const incoming = new Map();
  globalThis.document = { createElement: element };
  globalThis.window = {
    __JUCE__: {
      initialisationData: { __juce__sliders: ["time"], __juce__functions: [], __juce__toggles: [], __juce__comboBoxes: [] },
      backend: {
        addEventListener(name, callback) { incoming.set(name, callback); },
        emitEvent(name, event) { sent.push({ name, ...event }); },
      },
    },
  };
  try {
    const { getSliderState } = await importSource("../JUCE/modules/juce_gui_extra/native/typescript/webview-interop/dist/index.js");
    const { createRotaryControl } = await importSource("../source/ui/rotary.js");
    const typed = [];
    // Stands in for the plugin: "2.5 s" is a quarter of the way round, "banana" is nothing,
    // and "mine?" isn't for it (a plain number).
    const parse = text => {
      typed.push(text);
      return Promise.resolve(text === "2.5 s" ? 0.25 : text === "banana" ? -1 : undefined);
    };
    const control = createRotaryControl("time", getSliderState("time"), 0.5, [], () => Promise.resolve("~1.20 s"), undefined, parse);
    const [, , value, entry] = control.children;
    const receive = incoming.get("__juce__slidertime");
    receive({ eventType: "propertiesChanged", name: "Time", label: "%", start: 0, end: 100, interval: 0, skew: 1 });
    receive({ eventType: "valueChanged", value: 50 });
    await new Promise(resolve => setTimeout(resolve, 0));
    assert.equal(value.textContent, "~1.20 s");
    sent.length = 0;
    const enter = async () => {
      entry.events.get("keydown")({ key: "Enter", preventDefault() {} });
      await new Promise(resolve => setTimeout(resolve, 0));
    };

    value.trigger("dblclick");
    assert.equal(entry.value, "1.20 s");   // the readout, units and all, without the "~"

    entry.value = "banana";
    await enter();
    assert.equal(entry.attributes.get("aria-invalid"), "true");
    assert.equal(entry.hidden, false);
    assert.equal(sent.length, 0);

    entry.value = "2.5 s";
    await enter();
    assert.equal(entry.hidden, true);
    assert.deepEqual(sent.map(event => event.eventType), ["sliderDragStarted", "valueChanged", "sliderDragEnded"]);
    assert.ok(Math.abs(sent[1].value - 25) < 0.000001);
    sent.length = 0;

    // Not the plugin's: read as a plain number on the knob's scale, its unit allowed.
    value.trigger("dblclick");
    entry.value = "40 %";
    await enter();
    assert.equal(entry.hidden, true);
    assert.ok(Math.abs(sent[1].value - 40) < 0.000001);
    assert.deepEqual(typed, ["banana", "2.5 s", "40 %"]);
    sent.length = 0;

    // A slow reply for a box that was closed and opened again doesn't apply to the new box.
    let answer;
    const slow = createRotaryControl("time", getSliderState("time"), 0.5, [], () => Promise.resolve("~1.20 s"), undefined,
      () => new Promise(resolve => { answer = resolve; }));
    const [, , slowValue, slowEntry] = slow.children;
    receive({ eventType: "valueChanged", value: 50 });
    await new Promise(resolve => setTimeout(resolve, 0));
    sent.length = 0;
    slowValue.trigger("dblclick");
    slowEntry.value = "3 s";
    slowEntry.events.get("keydown")({ key: "Enter", preventDefault() {} });
    slowEntry.events.get("keydown")({ key: "Escape", preventDefault() {} });
    slowValue.trigger("dblclick");
    answer(0.75);
    await new Promise(resolve => setTimeout(resolve, 0));
    assert.equal(slowEntry.hidden, false);
    assert.equal(sent.length, 0);
  } finally {
    delete globalThis.document;
    delete globalThis.window;
  }
});

test("a stepped knob takes typing when the plugin reads the text, and lands on a step", async () => {
  const sent = [];
  const incoming = new Map();
  globalThis.document = { createElement: element };
  globalThis.window = {
    __JUCE__: {
      initialisationData: { __juce__sliders: ["clock"], __juce__functions: [], __juce__toggles: [], __juce__comboBoxes: [] },
      backend: {
        addEventListener(name, callback) { incoming.set(name, callback); },
        emitEvent(name, event) { sent.push({ name, ...event }); },
      },
    },
  };
  try {
    const { getSliderState } = await importSource("../JUCE/modules/juce_gui_extra/native/typescript/webview-interop/dist/index.js");
    const { createRotaryControl } = await importSource("../source/ui/rotary.js");
    const labels = ["2 kHz", "4 kHz", "8 kHz"];
    const plainStepped = createRotaryControl("clock", getSliderState("clock"), 1, labels);
    const typedStepped = createRotaryControl("clock", getSliderState("clock"), 1, labels, () => Promise.resolve(""), () => true,
      () => Promise.resolve(0.6));   // between steps 1 and 2, nearer 1
    const receive = incoming.get("__juce__sliderclock");
    receive({ eventType: "propertiesChanged", name: "Clock", label: "", start: 0, end: 2, interval: 1, skew: 1 });
    receive({ eventType: "valueChanged", value: 2 });
    await new Promise(resolve => setTimeout(resolve, 0));

    const [, , plainValue, plainEntry] = plainStepped.children;
    plainValue.trigger("dblclick");
    assert.equal(plainEntry.hidden, true);   // no typing without the plugin reading it

    const [, , value, entry] = typedStepped.children;
    value.trigger("dblclick");
    assert.equal(entry.hidden, false);
    assert.equal(entry.value, "8 kHz");
    sent.length = 0;
    entry.value = "5k";
    entry.events.get("keydown")({ key: "Enter", preventDefault() {} });
    await new Promise(resolve => setTimeout(resolve, 0));
    assert.equal(entry.hidden, true);
    assert.equal(sent[1].value, 1);   // snapped to the middle step
  } finally {
    delete globalThis.document;
    delete globalThis.window;
  }
});
