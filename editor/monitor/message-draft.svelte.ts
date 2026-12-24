import type { DeviceModel } from "../lib/models.ts";
import type { Status } from "./midi-connection.svelte.ts";
import {
  channelMessage, displayTextMessage, ledTestMessage, readSysEx, switchEventMessage, tapInterval,
} from "../lib/midi-messages.ts";

export type MessageKind = "cc" | "pc" | "sysex" | "led" | "switch" | "tempo" | "display" | "diagnostics";

export const messageKinds: [MessageKind, string][] = [
  ["cc", "Control Change"], ["pc", "Program Change"], ["sysex", "SysEx (hex)"], ["led", "Switch LED test"],
  ["switch", "Switch gesture"], ["tempo", "Tap tempo"], ["display", "Host display text"],
  ["diagnostics", "Open Captain MIDI diagnostics"],
];

export const switchKinds: MessageKind[] = ["led", "switch", "tempo"];
const sysExKinds: MessageKind[] = ["sysex", "led", "diagnostics"];

/** What the composer form holds; `compose` turns it into bytes or throws a message for the user. */
export class MessageDraft {
  kind = $state<MessageKind>("cc");
  channel = $state<number | null>(1);
  number = $state<number | null>(80);
  value = $state<number | null>(127);
  displayChannel = $state<number | null>(1);
  displayText = $state("");
  hex = $state("");
  footswitch = $state("1");
  controlChannel = $state<number | null>(16);
  color = $state("#ffa000");
  event = $state("1");
  bpm = $state<number | null>(120);
  status = $state<Status>({ text: "" });
  hexError = $state("");

  needsSysEx = $derived(sysExKinds.includes(this.kind));
  testsSwitch = $derived(switchKinds.includes(this.kind));

  setKind(kind: MessageKind) {
    this.kind = kind;
    this.status = { text: "" };
    this.hexError = "";
    // Tap tempo only sends gestures that a tempo assignment can track.
    if (kind === "tempo" && !["1", "3"].includes(this.event)) this.event = "1";
  }

  setModel(model: DeviceModel) {
    if (!model.keys.includes(this.footswitch)) this.footswitch = "1";
    this.status = { text: "" };
  }

  /** Applies a test link such as `#model=10s&switch=2&mode=led&color=00ff00` from the editor. */
  applyTest(test: URLSearchParams, model: DeviceModel) {
    const mode = test.get("mode") as MessageKind | null;
    if (mode && switchKinds.includes(mode)) this.kind = mode;
    const testSwitch = test.get("switch");
    if (testSwitch && model.keys.includes(testSwitch)) this.footswitch = testSwitch;
    const channel = Number(test.get("channel"));
    if (Number.isInteger(channel) && channel >= 1 && channel <= 16) this.controlChannel = channel;
    const event = test.get("event");
    if (event && ["1", "2", "3", "4", "5"].includes(event)) this.event = event;
    const color = test.get("color");
    if (color && /^[0-9a-f]{6}$/i.test(color)) this.color = "#" + color.toLowerCase();
    this.setKind(this.kind);
  }

  compose(turnOff = false) {
    const number = (value: number | null) => value ?? Number.NaN;
    switch (this.kind) {
      case "display":
        return displayTextMessage(number(this.displayChannel), this.displayText);
      case "diagnostics":
        return [0xf0, 0x7d, 0x4f, 0x43, 1, 0xf7];
      case "sysex":
        return readSysEx(this.hex);
      case "led":
        return ledTestMessage(this.footswitch, turnOff ? "#000000" : this.color);
      case "switch":
      case "tempo":
        return switchEventMessage(number(this.controlChannel), this.footswitch, Number(this.event));
      default:
        return channelMessage(this.kind, number(this.channel), number(this.number), number(this.value));
    }
  }

  tapInterval() {
    return this.kind === "tempo" ? tapInterval(this.bpm ?? Number.NaN) : 0;
  }
}
