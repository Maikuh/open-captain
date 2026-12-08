import { connectedPorts, describeMidi, hexBytes, maxSysExBytes, portName, presetCommandForMidi } from "../lib/midi-messages.ts";
import type { Status } from "./editor-state.svelte.ts";

export interface LearnedMessage {
  command: string;
  description: string;
  hex: string;
}

interface Capture {
  port: MIDIInput;
  /** Whether `open()` was called, so stopping must close the port. */
  started: boolean;
  receive: (event: MIDIMessageEvent) => void;
}

interface SessionHooks {
  /** False once the dialog closed or another session replaced this one. */
  active: () => boolean;
  /** The capture stopped itself at `maxLearnMessages`. */
  onfull: () => void;
}

export const maxLearnMessages = 32;
// Reopening a port before its close settles fails, so each open waits for the last close.
const closingPorts = new WeakMap<MIDIInput, Promise<unknown>>();
/** The last input the user picked, kept for later sessions. */
let preferredInput = "";

/** One opening of the Learn MIDI dialog: its MIDI access, capture and captured messages. */
export class LearnSession {
  access = $state.raw<MIDIAccess | null>(null);
  capture = $state.raw<Capture | null>(null);
  connecting = $state(false);
  ports = $state.raw<MIDIInput[]>([]);
  input = $state("");
  includeSysEx = $state(false);
  messages = $state<LearnedMessage[]>([]);
  skippedSysEx = $state(0);
  status = $state<Status>({ text: "" });
  retry = $state(false);
  readonly existing: string;
  #hooks: SessionHooks;

  constructor(existing: string, hooks: SessionHooks) {
    this.existing = existing;
    this.#hooks = hooks;
  }

  get countText() {
    const count = this.messages.length;
    const skipped = this.skippedSysEx;
    return count + (count === 1 ? " message captured" : " messages captured") +
      (skipped ? " · " + skipped + " SysEx skipped (invalid or over " + maxSysExBytes + " bytes)" : "");
  }

  report(text: string, error = false) {
    this.status = { text, error };
  }

  #refresh = () => {
    if (this.#hooks.active() && !this.connecting) this.refreshInputs();
  };

  release() {
    this.#stop();
    this.access?.removeEventListener("statechange", this.#refresh);
  }

  #stop() {
    if (!this.capture) return;
    const { port, receive, started } = this.capture;
    this.capture = null;
    port.removeEventListener("midimessage", receive);
    if (started) closingPorts.set(port, port.close().catch(() => {}));
  }

  #finish(message?: string) {
    this.#stop();
    this.report(message ?? (this.messages.length ? "Review the messages before applying." : "No supported messages captured."));
  }

  refreshInputs() {
    const ports = connectedPorts(this.access!.inputs);
    const lost = this.capture && !ports.includes(this.capture.port);
    const previous = this.input || preferredInput;
    const selected = ports.find((port) => port.id === previous) ?? (!previous && ports.length === 1 ? ports[0] : null);
    this.ports = ports;
    this.input = selected?.id ?? "";
    if (lost) {
      this.#stop();
      this.report("The selected MIDI input disconnected." +
        (this.messages.length ? " Review the messages captured so far." : ""), true);
      return;
    }
    if (!this.capture && !this.messages.length) {
      this.report(selected ? "Start capture, then send MIDI from the selected input." : ports.length ?
        "Choose the input that will send the message." : "Connect a MIDI controller or enable a virtual MIDI port.");
    }
  }

  async connect(includeSysEx = false) {
    this.connecting = true;
    this.retry = false;
    this.report(includeSysEx ? "Waiting for browser SysEx permission…" : "Waiting for browser MIDI permission…");
    let error;
    try {
      const access = await navigator.requestMIDIAccess({ sysex: includeSysEx });
      if (!this.#hooks.active()) return;
      if (includeSysEx && !access.sysexEnabled) throw new Error("SysEx access unavailable.");
      this.access?.removeEventListener("statechange", this.#refresh);
      this.access = access;
      access.addEventListener("statechange", this.#refresh);
    } catch {
      if (!this.#hooks.active()) return;
      if (includeSysEx) {
        this.includeSysEx = false;
        error = "SysEx access was not granted. You can still capture other MIDI messages.";
      } else {
        this.retry = true;
        error = "MIDI access failed. Allow MIDI in your browser and retry.";
      }
    }
    this.connecting = false;
    if (this.access) this.refreshInputs();
    if (error) this.report(error, true);
    else if (includeSysEx) this.report("SysEx capture enabled.");
  }

  chooseInput(id: string) {
    this.input = id;
    preferredInput = id;
    this.refreshInputs();
  }

  setSysEx(checked: boolean) {
    this.includeSysEx = checked;
    if (checked && !this.access!.sysexEnabled) void this.connect(true);
    else this.report(checked ? "SysEx capture enabled." : "SysEx capture off.");
  }

  toggleCapture() {
    if (this.capture) {
      this.#finish();
      return;
    }
    const port = this.access!.inputs.get(this.input);
    if (port?.state === "connected") void this.#listen(port);
  }

  remove(index: number) {
    this.messages.splice(index, 1);
    this.report("Removed message " + (index + 1) + ".");
  }

  /** The commands to write: the captured sequence, after the existing commands unless replacing them. */
  commands(replace: boolean) {
    const sequence = this.messages.map(({ command }) => command).join(" ");
    return [replace ? "" : this.existing, sequence].filter(Boolean).join(" ");
  }

  async #listen(port: MIDIInput) {
    const includeSysEx = this.includeSysEx && this.access!.sysexEnabled;
    const current = () => this.#hooks.active() && this.capture === capture;
    const capture: Capture = { port, started: false, receive: ({ data }) => {
      if (!current() || !data) return;
      let command;
      try {
        command = presetCommandForMidi(data, includeSysEx);
      } catch {
        this.skippedSysEx += 1;
        return;
      }
      if (!command) return;
      const noteOff = (data[0] & 0xf0) === 0x80;
      const description = describeMidi(data) + (noteOff ? " · Plays at velocity 0" : "");
      this.messages.push({ command, description, hex: hexBytes(data) });
      if (this.messages.length === maxLearnMessages) {
        this.#finish("Capture reached " + maxLearnMessages + " messages. Review them or remove one to capture more.");
        this.#hooks.onfull();
      }
    } };
    this.capture = capture;
    preferredInput = port.id;
    this.report("Opening " + portName(port) + "…");
    try {
      const closing = closingPorts.get(port);
      if (closing) await closing;
      if (!current()) return;
      capture.started = true;
      await port.open();
      if (!current()) return;
      port.addEventListener("midimessage", capture.receive);
      this.report("Capturing from " + portName(port) + ". Stop capture to review and apply.");
    } catch {
      if (!current()) return;
      this.#stop();
      this.refreshInputs();
      this.report("Could not open " + portName(port) + ". Try again or choose another input.", true);
    }
  }
}
