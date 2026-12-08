import { portName } from "../lib/midi-messages.ts";
import type { ActivityLog } from "./activity-log.svelte.ts";
import { clearOutput, type MidiConnection, type Status } from "./midi-connection.svelte.ts";

const ticksPerBeat = 24;

/** Measures the tempo of incoming MIDI Clock on the selected input. */
export class ClockInput {
  text = $state("Select a MIDI input to measure tempo.");

  #listening = false;
  #timer: ReturnType<typeof setTimeout> | undefined;
  #sampleAt: number | undefined;
  #sampleCount = 0;

  reset(listening = this.#listening) {
    this.#listening = listening;
    clearTimeout(this.#timer);
    this.#sampleAt = undefined;
    this.#sampleCount = 0;
    this.text = listening ? "Waiting for incoming clock." : "Select a MIDI input to measure tempo.";
  }

  tick(at: number) {
    clearTimeout(this.#timer);
    this.#timer = setTimeout(() => this.reset(), 500);
    if (this.#sampleAt === undefined) this.#sampleAt = at;
    else if (++this.#sampleCount === ticksPerBeat) {
      const elapsed = at - this.#sampleAt;
      if (elapsed > 0) this.text = "Incoming clock: " + (60000 / elapsed).toFixed(1) + " BPM";
      this.#sampleAt = at;
      this.#sampleCount = 0;
    }
  }
}

interface Run {
  output: MIDIOutput;
  bpm: number;
  opening: boolean;
  next: number;
  lastTick: number;
  timer?: ReturnType<typeof setTimeout>;
}

/** Sends MIDI Clock to the selected output, scheduled slightly ahead so timer jitter does not reach the pedal. */
export class ClockOutput {
  status = $state<Status>({ text: "" });
  running = $state(false);
  opening = $state(false);

  #run: Run | null = null;
  #deadlines = new WeakMap<MIDIOutput, number>();
  #connection: MidiConnection;
  #log: ActivityLog;

  constructor(connection: MidiConnection, log: ActivityLog) {
    this.#connection = connection;
    this.#log = log;
  }

  async start(transport: 0xfa | 0xfb, bpm: number) {
    const output = this.#connection.output;
    if (!output) return;
    this.stop();
    const run: Run = { output, bpm, opening: true, next: 0, lastTick: 0 };
    this.#set(run);
    try {
      if (!await this.#connection.openOutput(output) || document.hidden) {
        if (this.#run === run) this.stop("Clock was canceled.");
        return;
      }
      if (this.#run !== run) return;
      const at = Math.max(performance.now(), (this.#deadlines.get(output) ?? 0) + 1);
      output.send([transport], at);
      this.#log.recordMidi("Sent", output, Uint8Array.of(transport), at);
      run.opening = false;
      this.opening = false;
      run.lastTick = run.next = at;
      this.status = { text: "Sending " + bpm + " BPM to " + portName(output) + "." };
      this.#schedule(run);
    } catch {
      if (this.#run === run) {
        this.#set(null);
        this.status = { text: "Could not start MIDI Clock on " + portName(output) + ".", error: true };
      }
    }
  }

  setBpm(bpm: number) {
    const run = this.#run;
    if (!run) return;
    run.bpm = bpm;
    this.status = { text: "Sending " + bpm + " BPM to " + portName(run.output) + "." };
  }

  /** Stops the clock if the selected output is no longer the one it sends to. */
  checkOutput() {
    if (this.#run && this.#connection.output !== this.#run.output) this.stop("Clock output disconnected.");
  }

  stop(reason = "Clock stopped.", closing = false) {
    const run = this.#run;
    if (!run) return;
    this.#set(null);
    clearTimeout(run.timer);
    if (!run.opening && run.output.state === "connected") {
      try {
        if (closing) clearOutput(run.output);
        const at = closing ? 0 : Math.max(performance.now(), run.lastTick + 0.1);
        run.output.send([0xfc], at);
        this.#deadlines.set(run.output, at);
        this.#log.recordMidi("Sent", run.output, Uint8Array.of(0xfc), at || performance.now());
      } catch {
        this.status = { text: "Clock ended. The output could not receive MIDI Stop.", error: true };
        return;
      }
    }
    this.status = { text: reason };
  }

  #set(run: Run | null) {
    this.#run = run;
    this.running = Boolean(run);
    this.opening = Boolean(run?.opening);
  }

  #schedule(run: Run) {
    if (this.#run !== run) return;
    const now = performance.now();
    run.next = Math.max(now, run.next);
    try {
      while (run.next < now + 50) {
        run.output.send([0xf8], run.next);
        run.lastTick = run.next;
        run.next += 60000 / (run.bpm * ticksPerBeat);
      }
    } catch {
      this.stop("MIDI clock output disconnected.");
      return;
    }
    run.timer = setTimeout(() => this.#schedule(run), 20);
  }
}
