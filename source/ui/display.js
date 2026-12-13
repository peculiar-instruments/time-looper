import { getNativeFunction, getSliderState, getToggleState } from "./index.js";
import { describe } from "./describe.js";

// The loop window: shows the loop buffer, where the playhead is, and what the looper is
// doing. The Clock is visible as well as audible: the trace is drawn as sample-and-hold
// steps, coarser as the Clock drops.
//
// Audio comes from the processor through the native function "loopSnapshot", which
// returns { peaks: number[] (0..1), position: 0..1, windowStart: 0..1, layers: int }.
// While listening it shows what the loop would catch now, with the playhead at the right;
// while playing, the caught loop. windowStart dims what lies before Tape's Length window.
// The processor advertises it with initialisation data loopDisplay = true. Until it does,
// the window shows the controls' state over an empty trace and says it is not connected.

const data = window.__JUCE__.initialisationData;
const rotaryIds = new Set((data.rotaryParameters ?? []).map(p => p.id));
const toggleIds = new Set(data.toggleParameters ?? []);
const labelsOf = id => (data.rotaryParameters ?? []).find(p => p.id === id)?.valueLabels ?? [];
const connected = Boolean(data.loopDisplay?.[0] ?? data.loopDisplay);

const slider = id => (rotaryIds.has(id) ? getSliderState(id) : null);
const toggle = id => (toggleIds.has(id) ? getToggleState(id) : null);
const stepLabel = id => {
  const labels = labelsOf(id), state = slider(id);
  if (!state || labels.length < 2) return "";
  return labels[Math.round(state.getNormalisedValue() * (labels.length - 1))];
};
const isOn = id => Boolean(toggle(id)?.getValue());

export function createLoopDisplay(canvas, fields) {
  const snapshot = connected ? getNativeFunction("loopSnapshot") : null;
  const ctx = canvas.getContext("2d");
  let frame = { peaks: [], position: 1, windowStart: 0, layers: 0 };
  let waiting = false;
  let text = { length: "", loopModify: "", clock: "" };

  async function poll() {
    if (!snapshot || waiting) return;
    waiting = true;
    try { frame = (await snapshot()) ?? frame; } finally { waiting = false; }
  }

  async function refreshText() {
    const [length, loopModify, clock] = await Promise.all([
      rotaryIds.has("loop_length") ? describe("loop_length") : "",
      rotaryIds.has("loop_modify") ? describe("loop_modify") : "",
      rotaryIds.has("clock") ? describe("clock") : "",   // set only with Smooth on
    ]);
    text = { length, loopModify, clock };
  }

  function kHz() {
    const match = /([\d.]+)\s*kHz/i.exec(text.clock || stepLabel("clock"));
    return match ? Number(match[1]) : 64;
  }

  const shown = new Map();
  const set = (element, html) => { if (shown.get(element) !== html) { shown.set(element, html); element.innerHTML = html; } };

  function writeStatus() {
    const loopOn = isOn("loop_on");
    set(fields.loop, `Loop <b>${text.loopModify || stepLabel("loop_mode")}</b>`);
    set(fields.length, `Length <b>${text.length ?? ""}</b>`);
    const tags = [];
    tags.push(`<span class="tag">${loopOn ? "Looping" : "Listening"}</span>`);
    if (isOn("loop_overdub")) tags.push(`<span class="tag rec">${loopOn ? "Overdub" : "Overdub armed"}</span>`);
    if (isOn("loop_no_dub")) tags.push(`<span class="tag">No dub</span>`);
    if (isOn("wet_freeze")) tags.push(`<span class="tag frozen">Frozen</span>`);
    if (frame.layers > 1) tags.push(`<span class="tag">${frame.layers} layers</span>`);
    set(fields.tags, tags.join(""));
    // Listening build (issue #34): which reverb is in the slot, while Reverb is the wet mode.
    const mode = stepLabel("wet_mode");
    const reverb = mode === "Reverb" ? stepLabel("reverb_algo") : "";
    set(fields.wet, `Wet <b>${mode}${reverb ? ` ${reverb}` : ""}</b> &nbsp;·&nbsp; Routing <b>${stepLabel("routing")}</b>`);
    set(fields.clock, `Clock <b>${text.clock || stepLabel("clock")}</b>`);
  }

  function draw() {
    const ratio = window.devicePixelRatio || 1;
    const scale = Number(getComputedStyle(document.documentElement).getPropertyValue("--scale")) || 1;
    const w = Math.round(canvas.clientWidth * scale * ratio), h = Math.round(canvas.clientHeight * scale * ratio);
    if (canvas.width !== w || canvas.height !== h) { canvas.width = w; canvas.height = h; }
    const u = w / canvas.clientWidth;                       // pixels per CSS pixel
    ctx.clearRect(0, 0, w, h);

    const top = 34 * u, bottom = h - 32 * u, mid = (top + bottom) / 2, amp = (bottom - top) / 2;
    const left = 16 * u, right = w - 16 * u, span = right - left;

    // Graticule: centre line, quarter marks.
    ctx.strokeStyle = "rgba(255,207,122,.10)";
    ctx.lineWidth = u;
    ctx.beginPath();
    ctx.moveTo(left, mid); ctx.lineTo(right, mid);
    for (let q = 1; q < 4; ++q) { const x = left + span * q / 4; ctx.moveTo(x, top); ctx.lineTo(x, bottom); }
    ctx.stroke();

    // Sample-and-hold columns: 2 kHz is chunky, 64 kHz is nearly smooth.
    const k = Math.log(kHz() / 2) / Math.log(32);
    const columns = Math.max(24, Math.round(24 + k * (span / (2.5 * u) - 24)));
    const colW = span / columns;
    const peaks = frame.peaks ?? [];
    const loopOn = isOn("loop_on");
    const head = connected ? frame.position ?? 1 : loopOn ? 0 : 1;
    const windowStart = frame.windowStart ?? 0;
    const recording = loopOn && isOn("loop_overdub");

    for (let c = 0; c < columns; ++c) {
      let p = 0;
      if (peaks.length) {
        const a = Math.floor(c / columns * peaks.length), b = Math.max(a + 1, Math.floor((c + 1) / columns * peaks.length));
        for (let i = a; i < b; ++i) p = Math.max(p, peaks[i]);
      }
      const x = left + c * colW, centre = (c + .5) / columns;
      const behind = centre <= head;
      const height = Math.max(u, p * amp);
      // Before Tape's Length window: in the buffer but not played.
      ctx.fillStyle = centre < windowStart ? "rgba(255,207,122,.14)" : behind ? "rgba(255,207,122,.92)" : "rgba(255,207,122,.38)";
      ctx.fillRect(x + (colW > 4 * u ? u : 0), mid - height, Math.max(u, colW - (colW > 4 * u ? 2 * u : 0)), height * 2);
    }

    // Playhead with a glow; red while overdubbing.
    const x = left + span * head;
    const colour = recording ? "255,90,60" : "255,236,190";
    const glow = ctx.createLinearGradient(x - 18 * u, 0, x + 2 * u, 0);
    glow.addColorStop(0, `rgba(${colour},0)`);
    glow.addColorStop(1, `rgba(${colour},.22)`);
    ctx.fillStyle = glow;
    ctx.fillRect(x - 18 * u, top, 20 * u, bottom - top);
    ctx.fillStyle = `rgba(${colour},1)`;
    ctx.fillRect(x - u, top - 4 * u, 2 * u, bottom - top + 8 * u);

    if (!connected) {
      ctx.fillStyle = "rgba(255,207,122,.30)";
      ctx.font = `600 ${11 * u}px "PI Sans", system-ui, sans-serif`;
      ctx.textAlign = "center";
      ctx.fillText("NO LOOP FEED", left + span / 2, mid - 12 * u);
    }
  }

  // The snapshot crosses to the processor and back, so it goes at most 20 times a second;
  // drawing keeps the display's frame rate with the latest one.
  const snapshotMs = 1000 / 20;
  let last = 0, lastSnapshot = -Infinity;
  function tick(time) {
    if (time - lastSnapshot >= snapshotMs) { lastSnapshot = time; poll(); }
    if (time - last > 250) { last = time; refreshText(); }
    writeStatus();
    draw();
    requestAnimationFrame(tick);
  }
  refreshText();
  requestAnimationFrame(tick);
}
