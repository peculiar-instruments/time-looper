// A row of buttons for a stepped parameter, one per position, any number of positions
// (the listening build's Reverb selector, issue #34). Like the Wet Mode names on the
// switch: click a name to pick it; arrow keys step when focused.
//
// The host sees an ordinary stepped parameter; every pick is sent as one gesture so
// automation and undo record a single move.
export function createSelectorControl(id, state, positionLabels) {
  const control = document.createElement("div");
  const name = document.createElement("div");
  const row = document.createElement("div");
  control.className = "control selector-control";
  name.className = "selector-name";
  row.className = "selector-row";
  row.id = id;
  row.setAttribute("role", "radiogroup");
  control.append(name, row);

  const last = Math.max(1, positionLabels.length - 1);
  const options = positionLabels.map((text, index) => {
    const option = document.createElement("button");
    option.type = "button";
    option.className = "selector-option";
    option.textContent = text;
    option.disabled = true;
    option.setAttribute("role", "radio");
    option.addEventListener("click", () => select(index));
    row.append(option);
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
    row.setAttribute("aria-label", parameterName);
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

  control.addEventListener("keydown", event => {
    const moves = { ArrowUp: -1, ArrowLeft: -1, ArrowDown: 1, ArrowRight: 1 };
    if (!(event.key in moves)) return;
    event.preventDefault();
    select(current() + moves[event.key]);
    options[current()]?.focus();
  });

  state.propertiesChangedEvent.addListener(render);
  state.valueChangedEvent.addListener(render);
  render();
  return control;
}
