import type { DeviceModel } from "./models.ts";

export type FirmwareKind = "open-captain" | "stock" | "circuitpython";

const identityRequest = [0xf0, 0x7d, 0x4f, 0x43, 6, 0xf7];
export const releasesUrl = "https://github.com/Maikuh/open-captain/releases/latest";
export const stockUrl = "https://paintaudio.com/pages/surports";

export interface Identity {
  model: string;
  version: string;
  /** "installed" or "RAM trial". */
  install: string;
}

/** Names the firmware from a USB MIDI port's name and manufacturer, or returns null for other gear. */
export function firmwareFromPort(port: { name: string | null; manufacturer: string | null }): FirmwareKind | null {
  const text = (port.name ?? "") + " " + (port.manufacturer ?? "");
  if (/open captain/i.test(text)) return "open-captain";
  // FW5 is an Arduino build that names its interface. Earlier stock firmware ran on CircuitPython.
  if (/paintaudio|midi ?captain/i.test(text)) return "stock";
  return /circuitpython/i.test(text) ? "circuitpython" : null;
}

/** Names the firmware a setup drive belongs to from the names in its top folder. */
export function firmwareFromDrive(names: Iterable<string>): FirmwareKind | null {
  const entries = new Set([...names].map((name) => name.toLowerCase()));
  if (entries.has("opencp.id")) return "open-captain";
  if (["boot_out.txt", "code.py", "boot.py"].some((name) => entries.has(name))) return "circuitpython";
  return ["supersetup", "geeksetup", "timeengine"].some((name) => entries.has(name)) ? "stock" : null;
}

export function readIdentity(bytes: Uint8Array): Identity | null {
  if (bytes.length < 7 || bytes[4] !== 7 || bytes.at(-1) !== 0xf7 ||
      !identityRequest.slice(0, 4).every((byte, index) => bytes[index] === byte)) return null;
  const [model = "", version = "", install = ""] = String.fromCharCode(...bytes.subarray(5, -1)).split(";");
  return { model, version, install };
}

export interface PedalCheck {
  kind: FirmwareKind | null;
  /** Null for stock firmware and for Open Captain versions that do not answer. */
  identity: Identity | null;
}

/** Looks for a pedal among the MIDI ports and asks an Open Captain which version it runs. */
export async function checkPedal(access: MIDIAccess, timeoutMs = 1500): Promise<PedalCheck> {
  const connected = (port: MIDIPort) => port.state === "connected";
  const kinds = [...access.inputs.values(), ...access.outputs.values()].filter(connected).map(firmwareFromPort);
  const kind = kinds.find((found) => found === "open-captain") ?? kinds.find(Boolean) ?? null;
  if (kind !== "open-captain") return { kind, identity: null };
  const isCaptain = (port: MIDIPort) => connected(port) && firmwareFromPort(port) === "open-captain";
  const input = [...access.inputs.values()].find(isCaptain), output = [...access.outputs.values()].find(isCaptain);
  if (!input || !output || !access.sysexEnabled) return { kind, identity: null };
  let receive: ((event: MIDIMessageEvent) => void) | undefined;
  try {
    await Promise.all([input.open(), output.open()]);
    const identity = await new Promise<Identity | null>((resolve) => {
      const timer = setTimeout(() => resolve(null), timeoutMs);
      receive = ({ data }) => {
        const found = data && readIdentity(data);
        if (!found) return;
        clearTimeout(timer);
        resolve(found);
      };
      input.addEventListener("midimessage", receive);
      output.send(identityRequest);
    });
    return { kind, identity };
  } catch {
    return { kind, identity: null };
  } finally {
    if (receive) input.removeEventListener("midimessage", receive);
  }
}

export interface InstallGuide {
  file: string;
  /** Only the 10s has an installed build; the others run from memory until power-off. */
  persistent: boolean;
  bootloader: string[];
  /** Recovery guide section, for when the boot drive does not appear. */
  help: string;
}

/** Install steps for `model` coming from the firmware it runs now. */
export function installGuide(model: DeviceModel, from: FirmwareKind): InstallGuide {
  const persistent = model.id === "10s";
  const file = "open_captain_" + model.id + (persistent ? "" : "_ram_trial") + ".uf2";
  const stockUpdater = "Open MIDICAPTAINBOOT.HTML from the PaintAudio package for your exact model in desktop Chrome or Edge. " +
    "Click BOOT, select the pedal's serial port, and connect.";
  const wait = "Wait for the RPI-RP2 drive to appear.";
  if (from === "open-captain") {
    if (model.id === "10s") {
      return { file, persistent, help: "enter-bootsel-from-open-captain", bootloader: [
        "Eject OPENCP if it is mounted, then turn the pedal fully off, including batteries.",
        "Hold footswitch 1 and press the rotary knob down, and keep both held while powering on.", wait] };
    }
    return { file, persistent, help: "run-the-trial", bootloader: [
      "Turn off every power source, including USB, external power, and batteries. This ends the trial and starts the stock firmware.",
      ...installGuide(model, "stock").bootloader] };
  }
  if (model.segmented) {
    return { file, persistent, help: "open-the-boot-drive-on-duo-or-one", bootloader: [
      "Note the DIP switch positions, so you can restore them before returning to stock.",
      "Follow the serial console steps in the recovery guide to restart into the boot drive.", wait] };
  }
  if (from === "circuitpython") {
    return { file, persistent, help: "what-independent-bootsel-access-means", bootloader: [
      "This pedal runs stock firmware from before FW5. Its updater differs from the FW5 one, so do not mix files from both generations.",
      "Use the bootloader instructions that came with that firmware, or the BOOTSEL button inside the pedal.", wait] };
  }
  return { file, persistent, bootloader: [stockUpdater, wait],
    help: model.id === "expsw" ? "open-the-boot-drive-on-expsw" : "open-the-boot-drive-on-10s-lite-8-mini-6-or-nano-4" };
}
