import { describeMidi, hexBytes } from "./midi-messages.ts";
import { captainModels, simulatorLayout, type DeviceModel } from "./models.ts";
import { captainPageText } from "./page-text.ts";
import type { Diagnostic, SimulationView, Validator } from "./validator.ts";

// Page edits proposed from outside the editor, such as by an AI assistant over MCP.
// Everything works on text and returns text, so nothing is applied until a person accepts it.

export interface SettingChange {
  /** "globalsetup", or a switch such as "key1" or "keyA". */
  section: string;
  setting: string;
  /** Bracketed value as written in a page. Empty text removes the setting. */
  value: string;
}

export interface Proposal {
  text: string;
  diff: string;
  valid: boolean;
  diagnostics: Diagnostic[];
}

export type SimulationStep = { switch: string; gesture?: SimulationGesture } | { receive: string } | { wait: number };
export const simulationGestures = ["tap", "press", "hold", "release", "double"] as const;
export type SimulationGesture = (typeof simulationGestures)[number];

export function findModel(id = "10s"): DeviceModel {
  const model = captainModels.models.find((candidate) => candidate.id === id);
  if (!model) throw new Error("Unknown model " + id + ". Use " + captainModels.models.map(({ id }) => id).join(", ") + ".");
  return model;
}

function applyChange(text: string, { section, setting, value }: SettingChange) {
  const id = section.toLowerCase();
  const name = setting.trim();
  if (!/^(?:globalsetup|key[1-5a-e])$/.test(id)) throw new Error("Unknown section " + section + ". Use globalsetup, key1 to key5, or keyA to keyE.");
  if (!/^[\w.]+$/.test(name)) throw new Error("Invalid setting name " + setting + ".");
  if (/[\r\n]/.test(value)) throw new Error("Write the value of " + name + " on one line.");
  if (value.trim() && !/^(?:\[[^\[\]]*\]\s*)+$/.test(value.trim())) {
    throw new Error("Put every part of " + name + " in brackets, such as [1][CC][80][127].");
  }
  if (value.trim()) {
    const isCommands = /^(?:short_dw|short_up|long|long_up|double)\d+$|^exp[12]_(?:heel|toe)$/i.test(name);
    return captainPageText.withProperty(text, id, name.toLowerCase(), value.trim(), isCommands);
  }
  const page = captainPageText.parse(text);
  const removed = new Set(page.properties.get(id + "/" + name.toLowerCase())?.map(({ index }) => index));
  return page.lines.filter((_, index) => !removed.has(index)).join("\n");
}

/** A unified diff with three lines of context, or "" when nothing changed. */
export function lineDiff(before: string, after: string) {
  const a = before.split("\n"), b = after.split("\n");
  const common = Array.from({ length: a.length + 1 }, () => new Uint16Array(b.length + 1));
  for (let i = a.length - 1; i >= 0; i -= 1) {
    for (let j = b.length - 1; j >= 0; j -= 1) {
      common[i][j] = a[i] === b[j] ? common[i + 1][j + 1] + 1 : Math.max(common[i + 1][j], common[i][j + 1]);
    }
  }
  const rows: { mark: " " | "-" | "+"; line: string; a: number; b: number }[] = [];
  for (let i = 0, j = 0; i < a.length || j < b.length;) {
    if (i < a.length && j < b.length && a[i] === b[j]) rows.push({ mark: " ", line: a[i], a: i++, b: j++ });
    else if (i < a.length && (j === b.length || common[i + 1][j] >= common[i][j + 1])) rows.push({ mark: "-", line: a[i], a: i++, b: j });
    else rows.push({ mark: "+", line: b[j], a: i, b: j++ });
  }
  const shown = rows.map((_, index) => rows.slice(Math.max(0, index - 3), index + 4).some(({ mark }) => mark !== " "));
  const output: string[] = [];
  for (let start = shown.indexOf(true); start !== -1; start = shown.indexOf(true, start)) {
    let end = start;
    while (shown[end]) end += 1;
    const hunk = rows.slice(start, end);
    const size = (skip: string) => hunk.filter(({ mark }) => mark !== skip).length;
    output.push("@@ -" + (hunk[0].a + 1) + "," + size("+") + " +" + (hunk[0].b + 1) + "," + size("-") + " @@",
      ...hunk.map(({ mark, line }) => mark + line));
    start = end;
  }
  return output.join("\n");
}

export function proposeEdit(validate: Validator, text: string, changes: SettingChange[]): Proposal {
  const source = text.replace(/\r\n?/g, "\n");
  const edited = changes.reduce(applyChange, source);
  const { valid, diagnostics } = validate(edited);
  return { text: edited, diff: lineDiff(source, edited), valid, diagnostics };
}

/** What the firmware reads from a page, in a form that survives JSON. */
export function describePreset(validate: Validator, text: string) {
  const { valid, diagnostics } = validate(text);
  const page = validate.read(text);
  if (!page) return { valid, diagnostics };
  const switches = Object.fromEntries(page.keys.flatMap((key, index) => {
    const gestures = Object.fromEntries([...key.events].map(([name, { name: label, commands }]) =>
      [name, { ...(label ? { label } : {}), commands: commands.map(({ value }) => value).join(" ") }]));
    const colors = Object.fromEntries([...key.colors].map(([step, { value }]) => ["ledcolor" + step, value]));
    if (!key.events.size && !key.colors.size && !key.feedback && !key.settings.size) return [];
    return [[captainModels.keyOrder[index], { steps: key.steps, ledmode: key.ledMode, gestures, colors,
      feedback: key.feedback, settings: Object.fromEntries(key.settings) }]];
  }));
  return { valid, diagnostics, globalsetup: Object.fromEntries(page.settings), switches };
}

export function simulatePreset(validate: Validator, text: string, model: DeviceModel, steps: SimulationStep[]) {
  if (!validate(text).valid) throw new Error("Fix the errors in the page before simulating it.");
  let sent: string[] = [];
  let view: SimulationView | undefined;
  const { mask, menuControls, backKey } = simulatorLayout(model);
  const simulation = validate.simulate(0, [[0, text]], mask, menuControls, (port, bytes) => {
    if (port === 0) sent.push(describeMidi(bytes) + " (" + hexBytes(bytes) + ")");
  }, (next) => { view = next; }, backKey);
  sent = [];
  return steps.map((step) => {
    if ("receive" in step) {
      const bytes = step.receive.trim().split(/\s+/).map((byte) => Number.parseInt(byte, 16));
      if (!bytes.length || bytes.length > 64 || bytes.some((byte) => !(byte >= 0 && byte <= 255))) {
        throw new Error("Write received MIDI as up to 64 spaced hex bytes, such as B0 14 40.");
      }
      simulation.receive(bytes);
    } else if ("wait" in step) {
      if (!(step.wait >= 0 && step.wait <= 60000)) throw new Error("Wait from 0 to 60000 ms.");
      for (let left = Math.round(step.wait); left > 0; left -= 10) simulation.advance(Math.min(left, 10));
    } else {
      const index = captainModels.keyOrder.indexOf(String(step.switch).toUpperCase());
      if (index < 0 || !model.keys.includes(captainModels.keyOrder[index])) throw new Error(model.name + " has no switch " + step.switch + ".");
      const gesture = simulationGestures.indexOf(step.gesture ?? "tap");
      if (gesture < 0) throw new Error("Unknown gesture " + step.gesture + ".");
      simulation.gesture(index, gesture);
    }
    const rings = Object.fromEntries(model.keys.map((key) => {
      const at = captainModels.keyOrder.indexOf(key) * 3;
      return [key, Array.from(view!.leds.subarray(at, at + 3), (color) => "#" + color.toString(16).padStart(6, "0")).join(" ")];
    }));
    const result = { step, sent, display: { page: view!.name, action: view!.action, program: view!.program, bpm: view!.bpm }, rings };
    sent = [];
    return result;
  });
}

/** The sections of a Markdown guide by heading. */
export function guideSections(markdown: string) {
  const sections = new Map<string, string>();
  let title = "", fenced = false;
  for (const line of markdown.split("\n")) {
    if (line.startsWith("```")) fenced = !fenced;
    const heading = fenced ? null : /^#{2,4} (.+)$/.exec(line);
    if (heading) title = heading[1];
    if (title) sections.set(title, (sections.get(title) ?? "") + line + "\n");
  }
  return sections;
}
