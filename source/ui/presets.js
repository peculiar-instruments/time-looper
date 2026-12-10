import { getNativeFunction } from "./index.js";

// Reverb presets (listening build, issue #34), in the Tuning panel. A preset holds the
// reverb, its type and the seven voicing knobs, saved as a file on this computer by the
// plugin (so Logic, Ableton, AU and VST3 all see the same ones).
//
// - pick one from the menu, then Load (reverb, type and knobs) or Onto current
//   (type and knobs only: the same voicing on the reverb that is playing)
// - type a name (or keep the suggested one) and Save; the same name updates that preset
// - Delete asks once more, then moves it to the Trash
export function setUpReverbPresets(container, { reverbLabel, typeLabel, afterLoad }) {
  const list = getNativeFunction("reverbPresetList");
  const save = getNativeFunction("reverbPresetSave");
  const load = getNativeFunction("reverbPresetLoad");
  const remove = getNativeFunction("reverbPresetDelete");

  const box = document.createElement("div");
  box.className = "presets";
  box.innerHTML = `
    <div class="presets-row"><span class="presets-name">Reverb presets</span><span class="presets-status" role="status"></span></div>
    <div class="presets-row">
      <select class="presets-menu" aria-label="Reverb presets"></select>
      <button type="button" class="selector-option" data-action="load" title="Load the reverb, type and knobs">Load</button>
      <button type="button" class="selector-option" data-action="onto" title="Load the type and knobs onto the reverb playing now">Onto current</button>
    </div>
    <div class="presets-row">
      <input class="presets-input" type="text" maxlength="60" spellcheck="false" aria-label="Preset name">
      <button type="button" class="selector-option" data-action="save" title="Save the reverb, type and knobs under this name">Save</button>
      <button type="button" class="selector-option" data-action="delete" title="Delete the preset picked above (to the Trash)">Delete</button>
    </div>`;
  container.append(box);

  const menu = box.querySelector(".presets-menu");
  const input = box.querySelector(".presets-input");
  const status = box.querySelector(".presets-status");
  const deleteButton = box.querySelector('[data-action="delete"]');
  let presets = [];

  const say = (text, ok = true) => {
    status.textContent = text;
    status.dataset.ok = ok ? "true" : "false";
  };

  // A name to start from: "8-line Hall 1", the next number free.
  const suggest = () => {
    const base = `${reverbLabel()} ${typeLabel()}`.trim();
    let n = 1;
    while (presets.some(p => p.name.toLowerCase() === `${base} ${n}`.toLowerCase())) n++;
    return `${base} ${n}`;
  };

  async function refresh(select) {
    presets = [].concat((await list()) ?? []);
    menu.replaceChildren(...(presets.length ? presets.map(p => {
      const option = document.createElement("option");
      option.value = p.name;
      option.textContent = p.reverb || p.type ? `${p.name}  (${[p.reverb, p.type].filter(Boolean).join(" ")})` : p.name;
      return option;
    }) : [Object.assign(document.createElement("option"), { value: "", textContent: "No presets yet" })]));
    if (select && presets.some(p => p.name === select)) menu.value = select;
    menu.disabled = !presets.length;
    for (const action of ["load", "onto", "delete"])
      box.querySelector(`[data-action="${action}"]`).disabled = !presets.length;
    if (!input.value || input.dataset.suggested === "true") {
      input.value = suggest();
      input.dataset.suggested = "true";
    }
  }

  input.addEventListener("input", () => { input.dataset.suggested = "false"; });
  // Keep the suggested name in step with the reverb and type picked since.
  box.addEventListener("pointerenter", () => { if (input.dataset.suggested === "true") input.value = suggest(); });
  // Keys typed into the name stay in the name (not the host's shortcuts or the knobs).
  input.addEventListener("keydown", event => {
    event.stopPropagation();
    if (event.key === "Enter") box.querySelector('[data-action="save"]').click();
  });

  let confirmUntil = 0;
  const resetDelete = () => { confirmUntil = 0; deleteButton.textContent = "Delete"; deleteButton.dataset.confirm = "false"; };

  box.addEventListener("click", async event => {
    const action = event.target?.dataset?.action;
    if (!action) return;
    if (action !== "delete") resetDelete();
    const name = menu.value;
    if (action === "save") {
      const wanted = (input.dataset.suggested === "true" ? "" : input.value.trim()) || suggest();
      const result = await save(wanted);
      say(result?.message ?? "", Boolean(result?.ok));
      if (result?.ok) { input.dataset.suggested = "true"; input.value = ""; await refresh(wanted); }
    } else if ((action === "load" || action === "onto") && name) {
      const result = await load(name, action === "load");
      say(result?.message ?? "", Boolean(result?.ok));
      afterLoad?.();
    } else if (action === "delete" && name) {
      if (performance.now() > confirmUntil) {
        confirmUntil = performance.now() + 3000;
        deleteButton.textContent = "Sure?";
        deleteButton.dataset.confirm = "true";
        setTimeout(() => { if (performance.now() > confirmUntil) resetDelete(); }, 3100);
        return;
      }
      resetDelete();
      const result = await remove(name);
      say(result?.message ?? "", Boolean(result?.ok));
      await refresh();
    }
  });

  refresh();
  return { refresh };
}
