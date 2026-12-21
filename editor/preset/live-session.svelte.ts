import { liveRequestMessage, readLiveReport, switchEventMessage, midiSwitches } from "../lib/midi-messages.ts";
import { MidiConnection } from "../monitor/midi-connection.svelte.ts";
import type { Status } from "./editor-state.svelte.ts";

const renewMs = 2000;
const replyTimeoutMs = 3000;
const ringOff = ["#000000", "#000000", "#000000"];

/** Gestures a click can send, as external-control values in order. */
export const liveGestures = { tap: [1, 3], hold: [1, 2, 4], double: [5] } as const;
export type LiveGesture = keyof typeof liveGestures;

export interface PedalState {
  page: number;
  held: number;
  /** External control channel, or 0 when the pedal's page has it off. */
  controlChannel: number;
}

/** Mirrors a connected pedal: subscribes to its state reports and sends gestures back. */
export class LiveSession {
  /** Null until the pedal reports. */
  pedal = $state.raw<PedalState | null>(null);
  rings = $state<string[][]>(midiSwitches.split("").map(() => ringOff));
  silent = $state(false);
  readonly connection: MidiConnection;
  #brightness = 100;
  #timer: ReturnType<typeof setInterval> | undefined;
  #askedAt = 0;
  #output: MIDIOutput | null = null;
  #onpress: (key: string, page: number) => void;

  constructor(onpress: (key: string, page: number) => void) {
    this.#onpress = onpress;
    this.connection = new MidiConnection({
      message: ({ data }) => { if (data) this.#receive(data); },
      port: () => {},
      input: () => this.#forget(),
      outputsChanged: () => this.#choosePorts(),
      release: () => this.#unsubscribe(),
    });
  }

  status = $derived.by((): Status => {
    const { access, busy, sysexEnabled, inputId, outputId, status } = this.connection;
    if (!access || busy || !sysexEnabled || status.error) return status;
    if (!inputId || !outputId) return { text: "Select the pedal's MIDI input and output." };
    if (this.pedal) return { text: "Mirroring the pedal." };
    return this.silent ? { error: true,
      text: "No reply. Check the ports, and that the pedal runs an Open Captain version with live mode." } :
      { text: "Waiting for the pedal…" };
  });

  connect() {
    this.connection.checkSupport();
    if (this.connection.supported) void this.connection.connect(true);
  }

  disconnect() {
    this.connection.disconnect();
    this.#forget();
  }

  selectInput(id: string) {
    this.connection.selectInput(id);
  }

  selectOutput(id: string) {
    this.connection.selectOutput(id);
    void this.#subscribe();
  }

  send(index: number, gesture: LiveGesture) {
    const channel = this.pedal?.controlChannel;
    if (!channel || !this.#output) return;
    for (const event of liveGestures[gesture]) this.#output.send(switchEventMessage(channel, midiSwitches[index], event));
  }

  #choosePorts() {
    const { connection } = this;
    const pedal = (port: MIDIPort) => /open captain/i.test(port.name + " " + port.manufacturer);
    if (!connection.inputId) {
      const input = connection.inputs.find(pedal);
      if (input) connection.selectInput(input.id);
    }
    if (!connection.outputId) {
      const output = connection.outputs.find(pedal);
      if (output) connection.selectOutput(output.id);
    }
    void this.#subscribe();
  }

  async #subscribe() {
    const output = this.connection.output;
    if (output === this.#output) return;
    this.#unsubscribe();
    if (!output || !this.connection.sysexEnabled) return;
    if (!await this.connection.openOutput(output).catch(() => false) || this.#output) return;
    this.#output = output;
    this.#askedAt = Date.now();
    this.#renew();
    this.#timer = setInterval(() => this.#renew(), renewMs);
  }

  #renew() {
    if (!this.pedal && Date.now() - this.#askedAt >= replyTimeoutMs) this.silent = true;
    try {
      this.#output?.send(liveRequestMessage(true));
    } catch {
      this.#unsubscribe();
    }
  }

  #unsubscribe() {
    clearInterval(this.#timer);
    const output = this.#output;
    this.#output = null;
    this.#forget();
    try {
      if (output?.state === "connected") output.send(liveRequestMessage(false));
    } catch { /* The port is already gone, and the pedal stops by itself. */ }
  }

  #forget() {
    this.pedal = null;
    this.silent = false;
    this.rings = this.rings.map(() => ringOff);
  }

  #receive(bytes: Uint8Array) {
    const report = readLiveReport(bytes, this.#brightness);
    if (!report) return;
    this.#brightness = report.brightness;
    if (report.kind === "ring") {
      this.rings[report.key] = report.colors;
      return;
    }
    const pressed = report.held & ~(this.pedal?.held ?? report.held);
    this.pedal = { page: report.page, held: report.held, controlChannel: report.controlChannel };
    if (pressed) this.#onpress(midiSwitches[31 - Math.clz32(pressed)], report.page);
  }
}
