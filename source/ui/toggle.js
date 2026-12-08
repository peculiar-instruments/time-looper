// On/off button for a bool parameter (Loop, Freeze). Click toggles.
export function createToggleControl(id, state) {
  const control = document.createElement("div");
  const button = document.createElement("button");
  control.className = "control toggle-control";
  button.className = "toggle";
  button.id = id;
  button.type = "button";
  button.disabled = true;
  button.setAttribute("aria-pressed", "false");
  control.append(button);

  function render() {
    const { name } = state.properties;
    if (!name) return;
    button.disabled = false;
    button.textContent = name;
    button.setAttribute("aria-pressed", state.getValue() ? "true" : "false");
  }

  button.addEventListener("click", () => {
    state.setValue(!state.getValue());
    render();
  });

  state.propertiesChangedEvent.addListener(render);
  state.valueChangedEvent.addListener(render);
  render();
  return control;
}
