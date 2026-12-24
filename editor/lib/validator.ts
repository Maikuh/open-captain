import { captainValidatorWasm } from "./validator-wasm.ts";

export interface Diagnostic {
  /** One-based line, absent when the whole page is rejected. */
  line?: number;
  setting?: string;
  message: string;
  warning?: boolean;
  /** Set by the editor on switches the selected model lacks. */
  modelWarning?: boolean;
}

export interface PageLink {
  key: number;
  step: number;
  event: number;
  target: number | null;
  /** Slot of a direct page link that has no page. */
  missing: number | null;
}

export interface ValidationResult {
  valid: boolean;
  diagnostics: Diagnostic[];
  links?: PageLink[];
}

export interface SourceValue {
  line: number;
  /** Bracketed values as written in the page. */
  value: string;
}

export interface KeyEvent {
  program: boolean;
  name: string | null;
  commands: SourceValue[];
}

export interface KeyFeedback {
  kind: string;
  channel: number;
  number: number;
  off: number;
  on: number;
  steps: (number | "-")[];
}

export interface KeyModel {
  steps: number;
  ledMode: string;
  /** Keyed by event name and step, such as "short_up1". */
  events: Map<string, KeyEvent>;
  colors: Map<number, SourceValue>;
  feedback: KeyFeedback | null;
  /** Other switch settings away from their default, bracketed as the parser reads them. */
  settings: Map<string, string>;
}

export interface PageModel {
  valid: boolean;
  /** One-based header line per section, such as "globalsetup" or "key1". */
  sections: Map<string, number>;
  lines: { line: number; section: string; setting: string }[];
  settings: Map<string, string>;
  keys: KeyModel[];
  expression: Map<string, SourceValue[]>;
}

export interface SimulationView {
  slot: number;
  name: string;
  program: number | null;
  action: string;
  midi: string;
  leds: Uint32Array;
  held: number;
  bpm: number;
  menu: number;
  pageError: number;
  group: number;
  offset: number;
  theme: number;
}

export interface Simulation {
  gesture(key: number, gesture: number): void;
  advance(elapsed: number): void;
  receive(bytes: ArrayLike<number>): void;
}

export interface Validator {
  (text: string, current?: number, inventory?: Iterable<number>): ValidationResult;
  /** Builds the editor's page model, or null when the text exceeds the parser's buffer. */
  read(text: string): PageModel | null;
  simulate(slot: number, pages: Iterable<[number, string]>, activeKeys: number, menuControls: number,
    midi: (port: number, bytes: Uint8Array) => void, view: (view: SimulationView) => void,
    backKey?: number): Simulation;
}

interface ValidatorExports {
  memory: WebAssembly.Memory;
  input_address(): number;
  input_capacity(): number;
  midi_address(): number;
  slots_address(): number;
  validate_page(length: number): number;
  check_page_links(current?: number): void;
  read_page(length: number): number;
  simulate_start(slot: number, activeKeys: number, menuControls: number, backKey: number): void;
  simulate_advance(elapsed: number): void;
  simulate_gesture(key: number, gesture: number): void;
  simulate_receive(length: number): void;
}

interface RawLine {
  line: number;
  section: number;
  setting: string | null;
  kind: number;
  owner: number;
  step: number;
  event: number;
}

async function createValidator(): Promise<Validator> {
  // Codes follow McParseIssue in include/captain/config.h, then the editor-only checks in validator.c.
  const messages = [
    "", "Unknown setting. The firmware ignores it.",
    "Invalid setting value. Check the brackets and allowed values.",
    "Invalid command. Check the command name, arguments, and brackets.",
    "Page capacity exceeded. Reduce commands or stored data on this page.",
    "Unclosed section header. Add the closing bracket.",
    "Missing equals sign. Use setting = [value].",
    "Line exceeds the firmware's 2,047-byte limit.",
    "Remove the null byte from this line.",
    "The parser could not read this line.",
    "Program is above this page's limit, so the pedal sends the highest allowed program. Raise pc_bank_select or lower the value.",
  ];
  const warningCodes = [1, 10];
  // Order follows McEvent, McLightMode and the line kinds in validator.c.
  const eventNames = ["short_dw", "long", "short_up", "long_up", "double"];
  const ledModes = ["normal", "tap", "momentary", "momentary_inverse", "select", "select1", "select2", "select3", "select4", "select5"];
  const lineKinds = { commands: 1, name: 2, color: 3, expression: 4 };
  const keyLabels = "12345abcde";
  const encoder = new TextEncoder();
  const decoder = new TextDecoder();
  let diagnostics: Diagnostic[];
  let links: PageLink[];
  let model: { lines: RawLine[]; settings: Map<string, string>; keys: KeyModel[] };
  let simulation: { pages: Map<number, Uint8Array>; midi: Parameters<Validator["simulate"]>[4];
    view: Parameters<Validator["simulate"]>[5] };
  const noFileAccess = () => { throw new Error("The validator has no file access."); };
  const bytes = Uint8Array.from(atob(captainValidatorWasm), (char) => char.charCodeAt(0));
  const { instance } = await WebAssembly.instantiate(bytes, {
    editor: {
      diagnostic(line: number, code: number, address: number, length: number) {
        const setting = length ? decoder.decode(new Uint8Array(memory.buffer, address, length)) : "";
        diagnostics.push({ line, setting, message: messages[code], warning: warningCodes.includes(code) });
      },
      model_line(line: number, section: number, setting: number, length: number, kind: number, owner: number,
        step: number, event: number) {
        model.lines.push({ line, section, setting: setting ? readBytes(setting, length) : null, kind, owner, step, event });
      },
      model_setting(name: number, nameLength: number, value: number, valueLength: number) {
        model.settings.set(readBytes(name, nameLength), readBytes(value, valueLength));
      },
      model_key(key: number, steps: number, lightMode: number, status: number, number: number, off: number, on: number,
        count: number, values: number) {
        const stepValues = Array.from(new Uint8Array(memory.buffer, values, count), (value) => value === 255 ? "-" as const : value);
        const type = status >> 4 === 0xb ? "cc" : "pc";
        model.keys[key] = { steps, ledMode: ledModes[lightMode], events: new Map(), colors: new Map(), settings: new Map(),
          feedback: status ? { kind: type + (count ? "steps" : ""), channel: (status & 15) + 1, number, off, on,
            steps: stepValues } : null };
      },
      model_key_setting(key: number, name: number, nameLength: number, value: number, valueLength: number) {
        model.keys[key].settings.set(readBytes(name, nameLength), readBytes(value, valueLength));
      },
      model_event(key: number, step: number, event: number, program: number, name: number, length: number) {
        model.keys[key].events.set(eventNames[event] + step,
          { program: Boolean(program), name: name ? readBytes(name, length) : null, commands: [] });
      },
      page_link(key: number, step: number, event: number, target: number, missing: number) {
        // MC_NO_PAGE is 255. Targets and missing direct slots are mutually exclusive.
        links.push({ key, step, event, target: target === 255 ? null : target,
          missing: missing === 255 ? null : missing });
      },
      simulation_has_page(slot: number) {
        return simulation.pages.has(slot);
      },
      simulation_page(slot: number) {
        const content = simulation.pages.get(slot);
        if (!content || content.length > input_capacity()) return input_capacity() + 1;
        new Uint8Array(memory.buffer, input_address(), content.length).set(content);
        return content.length;
      },
      simulation_midi(port: number, address: number, length: number) {
        simulation.midi(port, new Uint8Array(memory.buffer, address, length));
      },
      simulation_view(slot: number, name: number, programMode: number, program: number, action: number, midi: number,
        leds: number, held: number, bpm: number, menu: number, pageError: number, group: number, offset: number,
        theme: number) {
        simulation.view({ slot, name: readText(name), program: programMode ? program : null,
          action: readText(action), midi: readText(midi), leds: new Uint32Array(memory.buffer, leds, 30).slice(),
          held, bpm, menu, pageError, group, offset, theme });
      },
    },
    // libc snprintf uses an in-memory stream. The unused OS file paths are disabled.
    wasi_snapshot_preview1: { fd_write: noFileAccess, fd_seek: noFileAccess, fd_close: noFileAccess },
  });
  const { memory, input_address, input_capacity, midi_address, slots_address, validate_page, check_page_links, read_page,
    simulate_start, simulate_advance, simulate_gesture, simulate_receive } = instance.exports as unknown as ValidatorExports;
  function readBytes(address: number, length: number) {
    return decoder.decode(new Uint8Array(memory.buffer, address, length));
  }

  function readText(address: number) {
    const bytes = new Uint8Array(memory.buffer, address, 32);
    return decoder.decode(bytes.subarray(0, bytes.indexOf(0)));
  }

  const validate = ((text: string, current?: number, inventory?: Iterable<number>): ValidationResult => {
    const content = encoder.encode(text);
    if (content.length > input_capacity()) {
      return {
        valid: false,
        diagnostics: [{ message: "A page must fit on the 512 KiB setup drive." }],
      };
    }
    new Uint8Array(memory.buffer, input_address(), content.length).set(content);
    diagnostics = [];
    const valid = Boolean(validate_page(content.length));
    const result: ValidationResult = { valid, diagnostics };
    if (valid && inventory) {
      const slots = new Uint8Array(memory.buffer, slots_address(), 100);
      slots.fill(0);
      for (const number of inventory) slots[number] = 1;
      links = [];
      check_page_links(current);
      result.links = links;
    }
    return result;
  }) as Validator;

  // Builds the editor's page model from the firmware parser. Source lines keep their
  // bracketed values so the editor can show them as written.
  validate.read = (text) => {
    const content = encoder.encode(text);
    if (content.length > input_capacity()) return null;
    new Uint8Array(memory.buffer, input_address(), content.length).set(content);
    model = { lines: [], settings: new Map(), keys: [] };
    const valid = Boolean(read_page(content.length));
    const source = text.split("\n");
    const value = (line: number) => {
      const assignment = source[line - 1];
      return /^\s*((?:\[[^\]]*\]\s*)*)/.exec(assignment.slice(assignment.indexOf("=") + 1))![1].trim();
    };
    const sections = new Map<string, number>();
    const expression = new Map<string, SourceValue[]>();
    const settings: PageModel["lines"] = [];
    for (const { line, section, setting, kind, owner, step, event } of model.lines) {
      const name = section === -1 ? "globalsetup" : section >= 0 ? "key" + keyLabels[section] : null;
      if (!setting) {
        if (name) sections.set(name, line);
        continue;
      }
      if (name) settings.push({ line, section: name, setting });
      const key = model.keys[owner];
      if (kind === lineKinds.commands) {
        const setting = eventNames[event] + step;
        if (!key.events.has(setting)) key.events.set(setting, { program: false, name: null, commands: [] });
        key.events.get(setting)!.commands.push({ line, value: value(line) });
      } else if (kind === lineKinds.color) {
        key.colors.set(step, { line, value: value(line) });
      } else if (kind === lineKinds.expression) {
        const setting = "exp" + (owner + 1) + (event ? "_toe" : "_heel");
        if (!expression.has(setting)) expression.set(setting, []);
        expression.get(setting)!.push({ line, value: value(line) });
      }
    }
    return { valid, sections, lines: settings, settings: model.settings, keys: model.keys, expression };
  };

  validate.simulate = (slot, pages, activeKeys, menuControls, midi, view, backKey = 0) => {
    simulation = { pages: new Map(Array.from(pages, ([slot, text]) => [slot, encoder.encode(text)])), midi, view };
    simulate_start(slot, activeKeys, menuControls, backKey);
    return {
      gesture: simulate_gesture,
      advance: simulate_advance,
      receive(bytes) {
        if (bytes.length > 64) throw new RangeError("Send one MIDI message of up to 64 bytes.");
        new Uint8Array(memory.buffer, midi_address(), bytes.length).set(bytes);
        simulate_receive(bytes.length);
      },
    };
  };
  return validate;
}

/** Resolves to null when WebAssembly is unavailable. */
export const validatorUnavailableMessage =
  "Firmware validator unavailable. Open the editor with all of its files in a WebAssembly-capable browser.";

export const captainValidator: Promise<Validator | null> = createValidator().catch(() => null);
