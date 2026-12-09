// On/off button for a bool parameter (Loop, Freeze, Overdub). Click toggles.
// With holdIsMomentary, pressing and holding turns it on only while held, like holding the
// pedal's footswitch; a short click still latches it on or off.
export const holdMilliseconds = 350;

export function createToggleControl(id, state, { holdIsMomentary = false } = {}) {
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

  if (holdIsMomentary) {
    let pressedAt = null;
    let turnedOn = false;
    button.addEventListener("pointerdown", event => {
      if (button.disabled || event.button !== 0) return;
      pressedAt = Date.now();
      turnedOn = !state.getValue();
      if (turnedOn) state.setValue(true);
      render();
    });
    const release = () => {
      if (pressedAt === null) return;
      const held = Date.now() - pressedAt >= holdMilliseconds;
      pressedAt = null;
      // Held: momentary, so let go turns it off. Short click: latch (on stays on; a click
      // on an engaged button turns it off).
      if (turnedOn ? held : true) state.setValue(false);
      render();
    };
    button.addEventListener("pointerup", release);
    button.addEventListener("pointerleave", release);
    button.addEventListener("pointercancel", release);
    button.addEventListener("keydown", event => {
      if (event.key !== " " && event.key !== "Enter") return;
      event.preventDefault();
      state.setValue(!state.getValue());
      render();
    });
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
