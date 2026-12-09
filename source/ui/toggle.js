// On/off button for a bool parameter (Loop, Freeze, Overdub). Click toggles.
// A momentary button is on only while held, like holding the pedal's footswitch with its
// Latch switch off (the pedal's default): press, play, let go.
export function createToggleControl(id, state, { momentary = false } = {}) {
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

  if (momentary) {
    let held = false;
    const press = () => {
      if (button.disabled || held) return;
      held = true;
      state.setValue(true);
      render();
    };
    const release = () => {
      if (!held) return;
      held = false;
      state.setValue(false);
      render();
    };
    button.addEventListener("pointerdown", event => {
      if (event.button !== 0) return;
      button.setPointerCapture?.(event.pointerId);
      press();
    });
    button.addEventListener("pointerup", release);
    button.addEventListener("pointercancel", release);
    button.addEventListener("lostpointercapture", release);
    button.addEventListener("keydown", event => {
      if (event.key !== " " && event.key !== "Enter") return;
      event.preventDefault();
      press();
    });
    button.addEventListener("keyup", event => {
      if (event.key !== " " && event.key !== "Enter") return;
      release();
    });
    button.addEventListener("blur", release);
  } else {
    button.addEventListener("click", () => {
      state.setValue(!state.getValue());
      render();
    });
  }

  state.propertiesChangedEvent.addListener(render);
  state.valueChangedEvent.addListener(render);
  render();
  return control;
}
