import { getNativeFunction } from "./index.js";

// A knob's readout in real units ("375 ms"), from the plugin. Calls are gathered for about a
// frame and asked in one round trip (describeParameters), so a burst of knob moves and the
// readouts they refresh cost one message to the plugin and one back per frame, not a pair
// per knob per move.
const describeMany = getNativeFunction("describeParameters");
const gatherMs = 15;
let waiting = null;   // id -> [{ resolve, reject }]

async function flush() {
  const batch = waiting;
  waiting = null;
  try {
    const texts = (await describeMany([...batch.keys()])) ?? {};
    for (const [id, callers] of batch) callers.forEach(c => c.resolve(texts[id] ?? ""));
  } catch (error) {
    for (const callers of batch.values()) callers.forEach(c => c.reject(error));
  }
}

export function describe(id) {
  return new Promise((resolve, reject) => {
    if (!waiting) {
      waiting = new Map();
      setTimeout(flush, gatherMs);
    }
    if (!waiting.has(id)) waiting.set(id, []);
    waiting.get(id).push({ resolve, reject });
  });
}
