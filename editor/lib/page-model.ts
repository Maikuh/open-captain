import { captainModels, type DeviceModel } from "./models.ts";
import type { KeyModel, PageModel } from "./validator.ts";

/** Gesture setting prefixes, in the order the switch inspector lists them. */
export const gestures = ["short_dw", "short_up", "long", "long_up", "double"] as const;
export type Gesture = (typeof gestures)[number];

export const gestureLabels: Record<Gesture, string> = {
  short_dw: "Press", short_up: "Short release", long: "Hold", long_up: "Long release", double: "Double press",
};

const keyNames = captainModels.keyOrder;
const ringHex = /^(?:\[\s*0x[0-9a-f]{1,6}\s*\]\s*){1,3}$/i;

/** The model views show until the firmware parser loads, or when a page exceeds its buffer. */
export function emptyPageModel(): PageModel {
  return {
    valid: true, sections: new Map(), lines: [], settings: new Map(), expression: new Map(),
    keys: [...keyNames].map(() => ({ steps: 1, ledMode: "normal", events: new Map(), colors: new Map(), settings: new Map(), feedback: null })),
  };
}

export function setting(page: PageModel, name: string, fallback = "") {
  return page.settings.get(name) ?? fallback;
}

export function isOn(value: string) {
  return /^(?:on|1)$/i.test(value);
}

export function keyModel(page: PageModel, key: string): KeyModel {
  return page.keys[keyNames.indexOf(key)];
}

export function commandText(lines: { value: string }[] = []) {
  return lines.map(({ value }) => value).filter(Boolean).join(" ");
}

export function eventCommands(page: PageModel, key: string, name: string) {
  return commandText(keyModel(page, key).events.get(name)?.commands);
}

export function eventName(page: PageModel, key: string, name: string) {
  return keyModel(page, key).events.get(name)?.name ?? "";
}

/** A bracketed switch setting, or `fallback` when the switch uses its default. */
export function keySetting(page: PageModel, key: string, name: string, fallback = "[off]") {
  return keyModel(page, key).settings.get(name) ?? fallback;
}

export function colorText(page: PageModel, key: string, index: number) {
  return keyModel(page, key).colors.get(index)?.value ?? "";
}

export function isRingColor(tokens: string) {
  return ringHex.test(tokens);
}

/** The RGB hex of a ring whose LEDs share one color, or "" when they differ or the text is not plain hex. */
export function uniformRingColor(tokens: string) {
  if (!ringHex.test(tokens)) return "";
  const colors = Array.from(tokens.matchAll(/\[\s*0x([0-9a-f]+)\s*\]/gi), ([, hex]) => hex.toUpperCase().padStart(6, "0"));
  return colors.every((color) => color === colors[0]) ? colors[0] : "";
}

/** A switch's first action name, "Assigned" when it only has commands, or "" when unused. */
export function assignmentSummary(page: PageModel, key: string) {
  let hasCommands = false;
  for (let step = 1; step <= keyModel(page, key).steps; step += 1) {
    for (const event of gestures) {
      const name = event + step;
      const label = eventName(page, key, name);
      if (label) return label;
      if (eventCommands(page, key, name)) hasCommands = true;
    }
  }
  return hasCommands ? "Assigned" : "";
}

/** The program number the display shows on page load, or null when it shows an action name. */
export function previewProgram(page: PageModel, model: DeviceModel) {
  const mode = setting(page, "display_mode", "auto");
  if (!model.segmented && mode === "action") return null;
  if ((model.segmented || mode === "auto") && !isOn(setting(page, "kemper_player"))) {
    const hasProgram = model.keys.some((key) => {
      const { steps, events } = keyModel(page, key);
      for (let step = 1; step <= steps; step += 1) {
        if (gestures.some((event) => events.get(event + step)?.program)) return true;
      }
      return false;
    });
    if (!hasProgram) return null;
  }
  const program = Number(setting(page, "pc_open_num", "0"));
  if (model.segmented) return program > 999 ? "HI-" : String(program).padStart(3, "0");
  const offset = Number(setting(page, "display_bank_offset", "0"));
  const group = /^abc(\d+)$/.exec(setting(page, "display_number_abc"));
  if (!group) return String(program + offset).padStart(3, "0");
  const width = Number(group[1]);
  return String(Math.floor(program / width) + offset) + String.fromCharCode(65 + program % width);
}
