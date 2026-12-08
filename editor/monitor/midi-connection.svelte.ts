import { connectedPorts, portName } from "../lib/midi-messages.ts";

export interface Status {
  text: string;
  error?: boolean;
}

/** Chrome's `MIDIOutput.clear()` drops queued messages; it is not in the standard typings. */
export const clearOutput = (port: MIDIOutput) => (port as MIDIOutput & { clear?(): void }).clear?.();

export interface ConnectionEvents {
  message(event: MIDIMessageEvent): void;
  port(port: MIDIPort, state: "connected" | "disconnected"): void;
  input(port: MIDIInput | null): void;
  outputsChanged(): void;
  release(): void;
}

export class MidiConnection {
  supported = $state(true);
  busy = $state(false);
  status = $state<Status>({ text: "Connect MIDI to list your ports." });
  access = $state.raw<MIDIAccess | null>(null);
  inputs = $state.raw<MIDIInput[]>([]);
  outputs = $state.raw<MIDIOutput[]>([]);
  preferredInput = $state("");
  preferredOutput = $state("");
  inputId = $derived(this.inputs.some(({ id }) => id === this.preferredInput) ? this.preferredInput : "");
  outputId = $derived(this.outputs.some(({ id }) => id === this.preferredOutput) ? this.preferredOutput : "");
  output = $derived(this.outputs.find(({ id }) => id === this.outputId) ?? null);
  sysexEnabled = $derived(Boolean(this.access?.sysexEnabled));

  #events: ConnectionEvents;
  #activeInput: MIDIInput | null = null;
  #knownPorts = new Map<string, MIDIPort>();
  #portsUsedForOutput = new Set<MIDIOutput>();

  constructor(events: ConnectionEvents) {
    this.#events = events;
  }

  get activeInput() {
    return this.#activeInput;
  }

  checkSupport() {
    this.supported = window.isSecureContext && typeof navigator.requestMIDIAccess === "function";
    if (this.supported) return;
    this.status = { error: true, text: window.isSecureContext ?
      "Web MIDI is unavailable in this browser. Open this page in Chrome or Edge." :
      "Web MIDI needs a secure context. Open this file directly in Chrome or Edge, or use a local server on localhost." };
  }

  async connect(sysex: boolean) {
    this.busy = true;
    this.status = { text: "Waiting for browser MIDI permission…" };
    try {
      const requested = await navigator.requestMIDIAccess({ sysex });
      if (requested !== this.access) this.#release();
      this.access = requested;
      requested.onstatechange = (event) => this.#updatePorts(event);
      this.#updatePorts();
      if (sysex && !requested.sysexEnabled) {
        this.status = { text: "MIDI access granted. SysEx permission is unavailable.", error: true };
      }
    } catch (error) {
      const name = error instanceof Error ? error.name : "Error";
      const denied = ["NotAllowedError", "SecurityError"].includes(name);
      const previous = this.access ? " The previous connection is still active." : "";
      this.status = { error: true, text: denied ?
        (sysex ? "MIDI and SysEx" : "MIDI") + " access was blocked. Check browser permissions and try again." + previous :
        "Could not connect to MIDI (" + name + ")." + previous };
    } finally {
      this.busy = false;
    }
  }

  disconnect() {
    this.#release();
    this.#knownPorts.clear();
    this.inputs = [];
    this.outputs = [];
    this.status = { text: "MIDI disconnected from this tab." };
  }

  selectInput(id: string) {
    this.preferredInput = id;
    this.#listen(this.inputs.find((port) => port.id === id) ?? null);
  }

  selectOutput(id: string) {
    this.preferredOutput = id;
  }

  /** Opens `port` for sending; returns false if the connection or selection changed meanwhile. */
  async openOutput(port: MIDIOutput) {
    const access = this.access;
    this.#portsUsedForOutput.add(port);
    await port.open();
    return this.access === access && this.output === port;
  }

  #updatePorts(event?: Event) {
    const access = this.access;
    if (!access) return;
    const inputs = connectedPorts(access.inputs);
    const outputs = connectedPorts(access.outputs);
    const ports = new Map<string, MIDIPort>([...inputs, ...outputs].map((port) => [port.type + ":" + port.id, port]));
    for (const [id, port] of this.#knownPorts) if (!ports.has(id)) this.#events.port(port, "disconnected");
    for (const [id, port] of ports) if (!this.#knownPorts.has(id)) this.#events.port(port, "connected");
    const changed = ports.size !== this.#knownPorts.size || [...ports.keys()].some((id) => !this.#knownPorts.has(id));
    this.#knownPorts = ports;
    if (changed || !event) {
      this.inputs = inputs;
      this.outputs = outputs;
    }
    this.#listen(inputs.find((port) => port.id === this.inputId) ?? null);
    this.#events.outputsChanged();
    const count = inputs.length + (inputs.length === 1 ? " input" : " inputs") + " · " +
      outputs.length + (outputs.length === 1 ? " output" : " outputs");
    const permission = access.sysexEnabled ? "SysEx enabled." : "SysEx off.";
    this.status = { text: (ports.size ? "MIDI available · " + count + " · " : "No MIDI ports detected. ") + permission };
  }

  #listen(port: MIDIInput | null) {
    if (port === this.#activeInput) return;
    this.#stopListening();
    if (!port) return;
    this.#activeInput = port;
    this.#events.input(port);
    port.onmidimessage = (event) => this.#events.message(event);
    port.open().catch(() => {
      if (this.#activeInput === port) this.status = { text: "Could not open " + portName(port) + " for input.", error: true };
    });
  }

  #stopListening() {
    const port = this.#activeInput;
    if (!port) return;
    this.#activeInput = null;
    this.#events.input(null);
    port.onmidimessage = null;
    port.close().catch(() => {});
  }

  #release() {
    this.#events.release();
    if (this.access) this.access.onstatechange = null;
    this.access = null;
    this.#stopListening();
    for (const port of this.#portsUsedForOutput) {
      clearOutput(port);
      port.close().catch(() => {});
    }
    this.#portsUsedForOutput.clear();
  }
}
