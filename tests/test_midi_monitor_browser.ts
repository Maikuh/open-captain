import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { chromium, type Page } from "playwright";
import { serveSite, siteOrigin } from "./site-server.ts";

declare global {
  interface Window {
    sentMidi: number[][];
    emitMidi(bytes: number[], timeStamp?: number): void;
    unplugOutput(): void;
  }
}

// A stand-in Web MIDI with one input and one output, so the monitor runs without hardware.
function installFakeMidi() {
  type Listener = ((event: { data: Uint8Array; timeStamp: number; currentTarget: unknown }) => void) | null;
  const port = (id: string, type: "input" | "output") => ({
    id, type, name: "Fake " + type, manufacturer: "Test", state: "connected", connection: "closed",
    onmidimessage: null as Listener,
    async open() { this.connection = "open"; return this; },
    async close() { this.connection = "closed"; return this; },
    send(data: number[]) { window.sentMidi.push(Array.from(data)); },
    clear() {},
  });
  const input = port("in-1", "input");
  const output = port("out-1", "output");
  const access = {
    inputs: new Map([[input.id, input]]),
    outputs: new Map([[output.id, output]]),
    sysexEnabled: false,
    onstatechange: null as ((event: unknown) => void) | null,
  };
  window.sentMidi = [];
  Object.defineProperty(navigator, "requestMIDIAccess", {
    value: async ({ sysex = false } = {}) => Object.assign(access, { sysexEnabled: sysex }),
  });
  window.emitMidi = (bytes, timeStamp = performance.now()) =>
    input.onmidimessage?.({ data: Uint8Array.from(bytes), timeStamp, currentTarget: input });
  window.unplugOutput = () => {
    output.state = "disconnected";
    access.outputs.delete(output.id);
    access.onstatechange?.({ port: output });
  };
}

async function sent(page: Page) {
  return page.evaluate(() => window.sentMidi.splice(0));
}

async function connect(page: Page) {
  await page.getByLabel("Include SysEx").check();
  await page.getByRole("button", { name: "Connect MIDI" }).click();
  await page.getByText("MIDI available · 1 input · 1 output · SysEx enabled.", { exact: true }).waitFor();
  await page.getByLabel("Listen from").selectOption("in-1");
  await page.getByLabel("Send to").selectOption("out-1");
}

async function checkTestLink(page: Page) {
  // The static page shows the default message until hydration applies the link.
  await page.getByLabel("Ring color").waitFor();
  assert.equal(await page.getByLabel("Captain model").inputValue(), "10s");
  assert.equal(await page.getByLabel("Message", { exact: true }).inputValue(), "led");
  assert.equal(await page.getByLabel("Footswitch").inputValue(), "2");
  assert.equal(await page.getByLabel("Ring color").inputValue(), "#00ff00");
  assert.equal(await page.getByRole("button", { name: "Send color" }).isDisabled(), true);
  await page.getByText("Select a MIDI output to send.", { exact: true }).waitFor();
}

async function checkActivity(page: Page) {
  const log = page.getByRole("region", { name: "MIDI activity log" });
  await page.evaluate(() => window.emitMidi([0xb0, 0x50, 0x7f]));
  const row = log.getByRole("listitem").filter({ hasText: "CC 80" });
  await row.waitFor();
  assert.match(await row.innerText(), /value 127/);
  assert.match(await row.innerText(), /B0 50 7F/);

  await page.getByLabel("Message type").selectOption("pc");
  await page.getByText("No events match these filters.", { exact: true }).waitFor();
  await page.getByLabel("Message type").selectOption("");
  await row.waitFor();

  await page.getByRole("button", { name: "Pause input" }).click();
  await page.evaluate(() => window.emitMidi([0xb0, 0x51, 0x01]));
  await page.getByRole("button", { name: "Pause input" }).click();
  assert.equal(await log.getByRole("listitem").filter({ hasText: "CC 81" }).count(), 0);

  for (let tick = 0; tick <= 24; tick++) await page.evaluate((at) => window.emitMidi([0xf8], at), 1000 + tick * 500 / 24);
  await page.getByText("Incoming clock: 120.0 BPM", { exact: true }).waitFor();
  assert.equal(await log.getByRole("listitem").filter({ hasText: "Timing clock" }).count(), 0);

  const download = page.waitForEvent("download");
  await page.getByRole("button", { name: "Export JSON" }).click();
  const file = await download;
  assert.equal(file.suggestedFilename(), "open-captain-midi.json");
  const exported = JSON.parse(await readFile(await file.path(), "utf8"));
  assert.ok(exported.events.some((event: { type: string; hex: string }) => event.type === "cc" && event.hex === "B0 50 7F"));
}

async function checkComposer(page: Page) {
  await sent(page);
  await page.getByRole("button", { name: "Send color" }).click();
  await page.getByText("Sent to Fake output.", { exact: true }).waitFor();
  const [led] = await sent(page);
  assert.deepEqual(led!.slice(0, 5), [0xf0, 0x00, 0x04, 0x10, 0x02]);
  assert.deepEqual(led!.slice(5, 8), [0x00, 0x7f, 0x00]);

  await page.getByLabel("Message", { exact: true }).selectOption("cc");
  await page.getByLabel("Channel", { exact: true }).fill("2");
  await page.getByLabel("CC number").fill("7");
  await page.getByLabel("CC value").fill("64");
  await page.getByRole("button", { name: "Send", exact: true }).click();
  await page.getByText("Sent to Fake output.", { exact: true }).waitFor();
  assert.deepEqual(await sent(page), [[0xb1, 7, 64]]);

  await page.getByLabel("Message", { exact: true }).selectOption("sysex");
  await page.getByLabel("Hex bytes").fill("F0 01");
  await page.getByRole("button", { name: "Send", exact: true }).click();
  assert.equal(await page.getByLabel("Hex bytes").getAttribute("aria-invalid"), "true");
  assert.deepEqual(await sent(page), []);
}

async function checkClockOutput(page: Page) {
  await page.getByRole("button", { name: "Start" }).click();
  await page.getByText("Sending 120 BPM to Fake output.", { exact: true }).waitFor();
  await page.waitForTimeout(100);
  await page.getByRole("button", { name: "Stop" }).click();
  await page.getByText("Clock stopped.", { exact: true }).waitFor();
  const clock = (await sent(page)).map(([status]) => status);
  assert.equal(clock[0], 0xfa);
  assert.ok(clock.includes(0xf8));
  assert.equal(clock.at(-1), 0xfc);
}

async function checkUnplug(page: Page) {
  await page.evaluate(() => window.unplugOutput());
  const log = page.getByRole("region", { name: "MIDI activity log" });
  await log.getByRole("listitem").filter({ hasText: "Disconnected" }).waitFor();
  await page.getByText("Select a MIDI output to send.", { exact: true }).waitFor();
  assert.equal(await page.getByRole("button", { name: "Send", exact: true }).isDisabled(), true);
}

async function main() {
  const browser = await chromium.launch();
  const errors: string[] = [];
  try {
    const page = await browser.newPage();
    page.on("pageerror", (error) => errors.push(error.message));
    await page.route(siteOrigin + "/**", serveSite);
    await page.addInitScript(installFakeMidi);
    await page.goto(siteOrigin + "/monitor/#model=10s&switch=2&mode=led&channel=16&color=00ff00");
    await checkTestLink(page);
    await connect(page);
    await checkActivity(page);
    await checkComposer(page);
    await checkClockOutput(page);
    await checkUnplug(page);
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
  console.log("MIDI monitor browser checks passed.");
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
