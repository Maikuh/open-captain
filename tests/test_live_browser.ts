import assert from "node:assert/strict";
import type { Page } from "playwright";
import { runBrowserTests } from "./browser.ts";

declare global {
  interface Window {
    sentMidi: number[][];
    pedalSends(bytes: number[]): void;
  }
}

const reportHeader = [0xf0, 0x7d, 0x4f, 0x43];

// A stand-in pedal: one input and one output named as the firmware names its USB port.
function installFakePedal() {
  const port = (id: string, type: "input" | "output") => ({
    id, type, name: "Open Captain", manufacturer: "Open Captain", state: "connected",
    onmidimessage: null as ((event: { data: Uint8Array }) => void) | null,
    async open() { return this; },
    async close() { return this; },
    send(data: number[]) { window.sentMidi.push(Array.from(data)); },
  });
  const input = port("in-1", "input"), output = port("out-1", "output");
  window.sentMidi = [];
  window.pedalSends = (bytes) => input.onmidimessage?.({ data: Uint8Array.from(bytes) });
  Object.defineProperty(navigator, "requestMIDIAccess", { value: async ({ sysex = false } = {}) => ({
    inputs: new Map([[input.id, input]]), outputs: new Map([[output.id, output]]), sysexEnabled: sysex, onstatechange: null }) });
}

const emit = (page: Page, bytes: number[]) => page.evaluate((data) => window.pedalSends(data), bytes);
const state = (slot: number, held: number, channel: number) => [...reportHeader, 4, slot, held & 127, held >> 7, channel, 100, 0xf7];

await runBrowserTests([{ name: "live-mode", async run({ open }) {
  const page = await open("/editor/", (page) => page.addInitScript(installFakePedal));
  const live = page.locator("#live-mode");
  await live.getByText("Live mode", { exact: true }).click();
  await live.getByRole("button", { name: "Connect pedal" }).click();
  await live.getByText("Waiting for the pedal…").waitFor();
  assert.deepEqual(await page.evaluate(() => window.sentMidi), [[...reportHeader, 3, 1, 0xf7]]);

  await emit(page, state(0, 0, 0));
  await live.getByText("Mirroring the pedal.").waitFor();
  const switches = live.getByRole("group", { name: "Pedal footswitches" });
  assert.equal(await switches.getByRole("button", { name: "3" }).isDisabled(), true);

  await emit(page, [...reportHeader, 5, 3, 127, 0, 0, 127, 0, 0, 0, 0, 0, 0xf7]);
  await emit(page, state(0, 4, 5));
  const third = switches.getByRole("button", { name: "3" });
  await live.locator("button[aria-pressed=true]").waitFor();
  assert.equal(await third.getAttribute("aria-pressed"), "true");
  assert.equal(await third.getAttribute("title"), "#fe0000 #fe0000 #000000");
  assert.equal(await page.locator("#switch-picker button[aria-pressed=true]").innerText().then((text) => text.trim()[0]), "3");

  await page.evaluate(() => window.sentMidi.splice(0));
  await switches.getByRole("button", { name: "E" }).click();
  assert.deepEqual(await page.evaluate(() => window.sentMidi.filter(([status]) => status !== 0xf0)), [[0xb4, 10, 1], [0xb4, 10, 3]]);
  await live.getByRole("button", { name: "Disconnect" }).click();
  await live.getByRole("button", { name: "Connect pedal" }).waitFor();
  assert.deepEqual((await page.evaluate(() => window.sentMidi)).at(-1), [...reportHeader, 3, 0, 0xf7]);
  assert.equal(await switches.count(), 0);
} }]);
