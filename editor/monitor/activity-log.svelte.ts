import { describeMidi, hexBytes, portName } from "../lib/midi-messages.ts";

export type MidiType = "note" | "pressure" | "cc" | "pc" | "pitch" | "sysex" | "realtime" | "system" | "connection";

export interface LogEntry {
  id: number;
  time: number;
  direction: string;
  port: string;
  name: string;
  portType: MIDIPortType;
  detail: string;
  type: MidiType;
  channel: number | null;
  bytes: Uint8Array | null;
  size: number;
  state: "message" | "connected" | "disconnected";
}

const logLimit = 250;
const rawCaptureLimit = 8192;
const channelTypes: MidiType[] = ["note", "note", "pressure", "cc", "pc", "pressure", "pitch"];

function midiType(status: number): MidiType {
  if (status < 0xf0) return channelTypes[(status >> 4) - 8];
  return status === 0xf0 ? "sysex" : status >= 0xf8 ? "realtime" : "system";
}

function portDetails(port: MIDIPort) {
  return { port: port.type + ":" + port.id, name: portName(port), portType: port.type };
}

export class ActivityLog {
  entries = $state.raw<LogEntry[]>([]);
  paused = $state(false);
  showClock = $state(false);
  filter = $state({ port: "", channel: "", type: "" });
  matching = $derived(this.entries.filter(({ port, channel, type }) =>
    (!this.filter.port || this.filter.port === port) &&
    (!this.filter.channel || Number(this.filter.channel) === channel) &&
    (!this.filter.type || this.filter.type === type)));

  #pending: LogEntry[] = [];
  #frame: number | null = null;
  #nextId = 0;

  #switchLabel: (key: string) => string;

  constructor(switchLabel: (key: string) => string) {
    this.#switchLabel = switchLabel;
  }

  record(entry: Omit<LogEntry, "id">) {
    this.#pending.push({ ...entry, id: this.#nextId++ });
    // Hidden tabs get no frames, so the batch would otherwise grow until the tab is shown.
    if (this.#pending.length >= 2 * logLimit) this.#pending = this.#pending.slice(-logLimit);
    // Batch bursts such as clock or SysEx dumps into one update per frame.
    this.#frame ??= requestAnimationFrame(() => this.#flush());
  }

  recordMidi(direction: string, port: MIDIPort, bytes: Uint8Array, time: number, label?: string) {
    const status = bytes[0];
    this.record({
      time, direction, ...portDetails(port), detail: label ?? describeMidi(bytes, this.#switchLabel),
      type: midiType(status), channel: status < 0xf0 ? (status & 15) + 1 : null, size: bytes.length,
      bytes: Uint8Array.from(bytes.subarray(0, rawCaptureLimit)), state: "message",
    });
  }

  recordPort(port: MIDIPort, state: "connected" | "disconnected") {
    this.record({
      time: performance.now(), direction: state === "connected" ? "Connected" : "Disconnected", ...portDetails(port),
      detail: port.type === "input" ? "Input" : "Output", type: "connection", channel: null, bytes: null, size: 0, state,
    });
  }

  receive(event: MIDIMessageEvent) {
    const { data, timeStamp } = event;
    if (this.paused || !data?.length) return;
    if (!this.showClock && (data[0] === 0xf8 || data[0] === 0xfe)) return;
    this.recordMidi("Received", event.currentTarget as MIDIInput, data, timeStamp);
  }

  clear() {
    if (this.#frame !== null) cancelAnimationFrame(this.#frame);
    this.#frame = null;
    this.#pending = [];
    this.entries = [];
    this.filter.port = "";
  }

  exportJson() {
    const events = this.matching.map(({ time, direction, name, portType, type, channel, detail, bytes, size }) => ({
      timeMs: time, direction, port: name, portType, type, channel, detail,
      hex: bytes ? hexBytes(bytes) : null, byteCount: size, truncated: Boolean(bytes && size > bytes.length),
    }));
    const json = JSON.stringify({ timeOrigin: new Date(performance.timeOrigin).toISOString(), events }, null, 2);
    return { count: events.length, file: new Blob([json], { type: "application/json" }) };
  }

  #flush() {
    this.#frame = null;
    this.entries = [...this.entries, ...this.#pending].slice(-logLimit);
    this.#pending = [];
  }
}
