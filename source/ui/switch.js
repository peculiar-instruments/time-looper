// Three-way toggle switch for a stepped parameter with three positions (Wet Mode, Routing,
// Loop Mode), drawn like the pedal's front-panel toggles: a lever that sits up, middle or
// down, with the position names beside it.
//
// - click a position name, or the lever's slot at that height, to go there
// - click the lever itself to step to the next position (wraps round)
// - arrow keys when focused: up / left = previous, down / right = next
//
// The host sees an ordinary stepped parameter; every change is sent as one gesture so
// automation and undo record a single move.
export function createSwitchControl(id, state, positionLabels) {
  const control = document.createElement("div");
  const name = document.createElement("div");
  const body = document.createElement("div");
  const slot = document.createElement("div");
  const lever = document.createElement("button");
  const names = document.createElement("div");
  control.className = "control switch-control";
  name.className = "switch-name";
  body.className = "switch-body";
  slot.className = "switch-slot";
  lever.className = "switch-lever";
  lever.id = id;
  lever.type = "button";
  lever.disabled = true;
  lever.title = "Click to step. Or click a position name.";
  names.className = "switch-names";
  names.setAttribute("role", "radiogroup");
  slot.append(lever);
  body.append(slot, names);
  control.append(name, body);

  const count = positionLabels.length;
  const last = Math.max(1, count - 1);
  const options = positionLabels.map((text, index) => {
    const option = document.createElement("button");
    option.type = "button";
    option.className = "switch-option";
    option.textContent = text;
    option.disabled = true;
    option.setAttribute("role", "radio");
    option.addEventListener("click", () => select(index));
    names.append(option);
    return option;
  });

  let ready = false;
  const current = () => Math.round(state.getNormalisedValue() * last);

  function render() {
    const { name: parameterName } = state.properties;
    const raw = state.getNormalisedValue();
    if (!parameterName || !Number.isFinite(raw)) return;
    ready = true;
    const index = current();
    name.textContent = parameterName;
    names.setAttribute("aria-label", parameterName);
    lever.disabled = false;
    lever.setAttribute("aria-label", `${parameterName}: ${positionLabels[index]}`);
    lever.dataset.position = String(index);
    options.forEach((option, i) => {
      option.disabled = false;
      option.setAttribute("aria-checked", i === index ? "true" : "false");
    });
  }

  function select(index) {
    if (!ready) return;
    const target = Math.max(0, Math.min(last, index));
    state.sliderDragStarted();
    state.setNormalisedValue(target / last);
    state.sliderDragEnded();
    render();
  }

  lever.addEventListener("click", () => select((current() + 1) % count));
  slot.addEventListener("click", event => {
    if (event.target !== slot) return;
    const box = slot.getBoundingClientRect();
    select(Math.floor(((event.clientY - box.top) / box.height) * count));
  });
  control.addEventListener("keydown", event => {
    const moves = { ArrowUp: -1, ArrowLeft: -1, ArrowDown: 1, ArrowRight: 1 };
    if (!(event.key in moves)) return;
    event.preventDefault();
    select(current() + moves[event.key]);
  });

  state.propertiesChangedEvent.addListener(render);
  state.valueChangedEvent.addListener(render);
  render();
  return control;
}
