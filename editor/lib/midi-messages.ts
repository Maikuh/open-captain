import { captainModels } from "./models.ts";

export const midiSwitches = captainModels.keyOrder;
export const maxSysExBytes = 64;

type Bytes = ArrayLike<number> & Iterable<number>;

export function portName(port: MIDIPort) {
  return port.name || port.manufacturer || "Unnamed MIDI port";
}

export function connectedPorts<Port extends MIDIPort>(map: ReadonlyMap<string, Port>) {
  return [...map.values()].filter((port) => port.state === "connected");
}

export function hexBytes(bytes: Bytes) {
  return Array.from(bytes, (byte) => byte.toString(16).toUpperCase().padStart(2, "0")).join(" ");
}

export function readSysEx(text: string) {
  const tokens = text.trim().split(/[\s,]+/);
  if (tokens.some((token) => !/^(?:0x)?[0-9a-f]{2}$/i.test(token))) {
    throw new Error("Use two hex digits per byte, separated by spaces.");
  }
  const bytes = tokens.map((token) => Number.parseInt(token, 16));
  checkSysExBytes(bytes);
  return bytes;
}

export function checkSysExBytes(bytes: number[] | Uint8Array) {
  if (bytes.length < 3 || bytes[0] !== 0xf0 || bytes.at(-1) !== 0xf7) {
    throw new Error("Enter one SysEx message beginning with F0 and ending with F7.");
  }
  if (bytes.length > maxSysExBytes) throw new Error("Open Captain accepts up to 64 bytes per SysEx message.");
  if (bytes.slice(1, -1).some((byte) => byte > 0x7f)) {
    throw new Error("Use data bytes 00–7F between F0 and F7.");
  }
}

export function channelMessage(kind: "cc" | "pc", channel: number, number: number, value?: number) {
  const inRange = (number: number | undefined, min: number, max: number): number is number =>
    Number.isInteger(number) && number! >= min && number! <= max;
  if (!inRange(channel, 1, 16)) throw new Error("Enter a MIDI channel from 1 to 16.");
  if (!inRange(number, 0, 127)) throw new Error("Enter a CC or program number from 0 to 127.");
  const index = channel - 1;
  if (kind === "pc") return [0xc0 | index, number];
  if (kind === "cc" && inRange(value, 0, 127)) return [0xb0 | index, number, value];
  throw new Error("Enter a CC value from 0 to 127.");
}

export function presetCommandForMidi(bytes: Uint8Array | null | undefined, includeSysEx: boolean) {
  if (!bytes?.length) return null;
  if (bytes[0] === 0xf0) {
    if (!includeSysEx) return null;
    checkSysExBytes(bytes);
    const payload = hexBytes(bytes.subarray(1, -1)).split(" ");
    return "[SysEx]" + payload.map((byte) => "[0x" + byte + "]").join("") + "[END]";
  }
  const [status, number, value] = bytes;
  const kind = status & 0xf0;
  if (number > 127 || bytes.length !== (kind === 0xc0 ? 2 : 3) || value > 127) return null;
  const channel = "[" + ((status & 0x0f) + 1) + "]";
  switch (kind) {
    case 0x80: return channel + "[NT][" + number + "][0]";
    case 0x90: return channel + "[NT][" + number + "][" + value + "]";
    case 0xb0: return channel + "[CC][" + number + "][" + value + "]";
    case 0xc0: return channel + "[PC][" + number + "][-]";
    default: return null;
  }
}

function switchNumber(name: string) {
  if (name.length !== 1 || !midiSwitches.includes(name)) throw new Error("Choose a footswitch.");
  return midiSwitches.indexOf(name) + 1;
}

export function ledTestMessage(switchName: string, color: string) {
  const number = switchNumber(switchName);
  if (!/^#[0-9a-f]{6}$/i.test(color)) throw new Error("Choose a valid RGB color.");
  const rgb = color.slice(1).match(/../g)!.map((part) => Number.parseInt(part, 16) >> 1);
  return [0xf0, 0x00, 0x04, 0x10, number, ...rgb, ...rgb, ...rgb, 0xf7];
}

export function switchEventMessage(channel: number, switchName: string, event: number) {
  if (!Number.isInteger(event) || event < 1 || event > 5) throw new Error("Choose a switch gesture.");
  return channelMessage("cc", channel, switchNumber(switchName), event);
}

export function displayTextMessage(channel: number, text: string) {
  if (text.length > 31 || /[^\x20-\x7e]/.test(text)) throw new Error("Enter up to 31 plain ASCII characters.");
  const cc = (number: number, value: number) => channelMessage("cc", channel, number, value);
  return [...cc(99, 79), ...cc(98, 67), ...cc(6, 2),
    ...Array.from(text, (character) => cc(6, character.charCodeAt(0))).flat(),
    ...cc(6, 1), ...cc(99, 127), ...cc(98, 127)];
}

const captainSysEx = [0xf0, 0x7d, 0x4f, 0x43];

/** Asks the pedal for state reports. It stops by itself unless this is repeated within five seconds. */
export function liveRequestMessage(on: boolean) {
  return [...captainSysEx, 3, Number(on), 0xf7];
}

export type LiveReport =
  | { kind: "state"; page: number; held: number; controlChannel: number }
  | { kind: "ring"; key: number; colors: string[] };

/** Reads a state report. `brightness` is the page's LED brightness, which ring colors are scaled by. */
export function readLiveReport(bytes: Uint8Array, brightness: number): LiveReport & { brightness: number } | null {
  if (!captainSysEx.every((byte, index) => bytes[index] === byte) || bytes.at(-1) !== 0xf7) return null;
  if (bytes[4] === 4 && bytes.length === 11) {
    return { kind: "state", page: bytes[5], held: bytes[6] | bytes[7] << 7, controlChannel: bytes[8], brightness: bytes[9] };
  }
  if (bytes[4] !== 5 || bytes.length !== 16 || bytes[5] < 1 || bytes[5] > midiSwitches.length) return null;
  const channel = (value: number) => Math.min(255, Math.round(value * 2 * 100 / Math.max(brightness, 1)));
  const colors = [6, 9, 12].map((at) => "#" + Array.from(bytes.subarray(at, at + 3), (value) =>
    channel(value).toString(16).padStart(2, "0")).join(""));
  return { kind: "ring", key: bytes[5] - 1, colors, brightness };
}

export function tapInterval(bpm: number) {
  if (!Number.isInteger(bpm) || bpm < 20 || bpm > 500) throw new Error("Enter a target BPM from 20 to 500.");
  return Math.round(60000 / bpm);
}

export function describeMidi(bytes: Uint8Array, switchLabel = (key: string) => key) {
  const [status, first, second, third] = bytes.subarray(0, 4);
  if (status === 0xf0) {
    const label = "SysEx · " + bytes.length + " bytes";
    if (first === 0x7d && second === 0x4f && third === 0x43 && bytes.at(-1) === 0xf7) {
      if (bytes[4] === 3) return "Open Captain live mode request";
      if (bytes[4] === 4 || bytes[4] === 5) return "Open Captain live " + (bytes[4] === 4 ? "state" : "ring");
      if (bytes[4] === 1 && bytes.length === 6) return "Open Captain MIDI diagnostics request";
      // Older firmware replies without the later counters: 0.2.32 stops at four, 0.2.33 at five.
      if (bytes[4] === 2 && [26, 31, 36].includes(bytes.length)) {
        const counters = Array.from({ length: (bytes.length - 6) / 5 }, (_, index) => {
          const offset = 5 + index * 5;
          return bytes.subarray(offset, offset + 5).reduce((value, byte, digit) => value + byte * 128 ** digit, 0);
        });
        return "USB TX drops " + counters[0] + " · DIN/RF TX drops " + counters[1] +
          " · DIN/RF RX overruns " + counters[2] + " · Max poll gap " + counters[3] + " µs" +
          (counters.length > 4 ? " · Commands dropped " + counters[4] : "") +
          (counters.length > 5 ? " · Long SysEx cuts " + counters[5] : "");
      }
    }
    if (first === 0 && second === 0x04 && third === 0x10) {
      const key = bytes.length === 15 ? midiSwitches[bytes[4] - 1] : "";
      return label + (key ? " · LED feedback for switch " + switchLabel(key) : " · PaintAudio");
    }
    const identification = bytes.subarray(1, Math.min(bytes.length - 1, first === 0 ? 4 : 2));
    return label + (identification.length ? " · ID " + hexBytes(identification) : "");
  }
  if (status >= 0xf0) {
    const system: Record<number, string> = {
      0xf1: "MIDI time code quarter frame", 0xf2: "Song position " + (first | second << 7),
      0xf3: "Song select " + first, 0xf6: "Tune request", 0xf8: "Timing clock",
      0xfa: "Start", 0xfb: "Continue", 0xfc: "Stop", 0xfe: "Active sensing", 0xff: "System reset",
    };
    return system[status] ?? "System message";
  }
  const channel = " · Ch " + ((status & 0x0f) + 1);
  switch (status & 0xf0) {
    case 0x80: return "Note Off " + first + " · velocity " + second + channel;
    case 0x90: return (second ? "Note On " : "Note Off ") + first + " · velocity " + second + channel;
    case 0xa0: return "Poly pressure " + first + " · value " + second + channel;
    case 0xb0: return "CC " + first + " · value " + second + channel;
    case 0xc0: return "Program Change " + first + channel;
    case 0xd0: return "Channel pressure " + first + channel;
    case 0xe0: return "Pitch bend " + ((first | second << 7) - 8192) + channel;
    default: return "MIDI data";
  }
}
