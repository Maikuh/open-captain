import assert from "node:assert/strict";
import { chromium, type Page } from "playwright";
import { serveSite, siteOrigin } from "./site-server.ts";

declare global {
  interface Window {
    playMidi(bytes: number[]): void;
    unplugInput(): void;
  }
}

// A stand-in Web MIDI with one input that dispatches events, as MIDI Learn listens with addEventListener.
function installFakeMidi() {
  const input = Object.assign(new EventTarget(), {
    id: "in-1", type: "input", name: "Fake input", manufacturer: "Test", state: "connected", connection: "closed",
    async open() { this.connection = "open"; return this; },
    async close() { this.connection = "closed"; return this; },
  });
  const access = Object.assign(new EventTarget(), { inputs: new Map([[input.id, input]]), outputs: new Map(), sysexEnabled: false });
  Object.defineProperty(navigator, "requestMIDIAccess", {
    value: async ({ sysex = false } = {}) => Object.assign(access, { sysexEnabled: sysex }),
  });
  window.playMidi = (bytes) => {
    if (input.connection !== "open") return;
    input.dispatchEvent(Object.assign(new Event("midimessage"), { data: Uint8Array.from(bytes) }));
  };
  window.unplugInput = () => {
    input.state = "disconnected";
    access.inputs.delete(input.id);
    access.dispatchEvent(Object.assign(new Event("statechange"), { port: input }));
  };
}

async function emit(page: Page, bytes: number[]) {
  await page.evaluate((data) => window.playMidi(data), bytes);
}

async function main() {
  const browser = await chromium.launch();
  try {
    const errors: string[] = [];
    const page = await browser.newPage();
    page.on("pageerror", (error) => errors.push(error.message));
    await page.route(siteOrigin + "/**", serveSite);
    await page.addInitScript(installFakeMidi);
    await page.goto(siteOrigin + "/editor/");

    const learn = page.getByRole("dialog", { name: "Learn MIDI" });
    const status = learn.getByRole("status");
    const button = (name: string) => learn.getByRole("button", { name, exact: true });
    const commands = page.getByLabel("Commands", { exact: true });
    await page.getByRole("button", { name: "Learn MIDI" }).click();
    await learn.getByText("page0.txt · MIDI · Switch 1 · Press · Step 1", { exact: true }).waitFor();
    await status.getByText("Start capture, then send MIDI from the selected input.").waitFor();
    assert.equal(await learn.getByLabel("MIDI input").inputValue(), "in-1");
    assert.equal(await button("Append sequence").isDisabled(), true);

    await button("Start capture").click();
    await status.getByText("Capturing from Fake input. Stop capture to review and apply.").waitFor();
    assert.equal(await learn.getByLabel("MIDI input").isDisabled(), true);
    await emit(page, [0xb0, 20, 64]);
    await emit(page, [0xc1, 3]);
    await emit(page, [0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7]);
    await learn.getByText("2 messages captured", { exact: true }).waitFor();
    await button("Stop capture").click();
    await status.getByText("Review the messages before applying.").waitFor();
    const messages = learn.getByRole("region", { name: "Captured messages" }).getByRole("listitem");
    assert.equal(await messages.count(), 2);
    assert.match(await messages.first().innerText(), /B0 14 40/);

    await button("Remove message 1").click();
    await status.getByText("Removed message 1.").waitFor();
    assert.equal(await messages.count(), 1);
    assert.equal(await button("Remove message 1").evaluate((remove) => remove === document.activeElement), true);

    await learn.getByLabel("Include SysEx").check();
    await status.getByText("SysEx capture enabled.").waitFor();
    await button("Capture more").click();
    await status.getByText("Capturing from Fake input.", { exact: false }).waitFor();
    await emit(page, [0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7]);
    await learn.getByText("2 messages captured", { exact: true }).waitFor();
    await button("Stop capture").click();
    assert.equal(await button("Replace commands").isVisible(), false);
    await button("Append sequence").click();
    assert.equal(await learn.isVisible(), false);
    assert.equal(await commands.inputValue(), "[2][PC][3][-] [SysEx][0x7E][0x7F][0x06][0x01][END]");
    await page.getByText("Appended MIDI messages for switch 1.", { exact: true }).waitFor();

    await page.getByRole("button", { name: "Learn MIDI" }).click();
    await button("Start capture").click();
    await status.getByText("Capturing from Fake input.", { exact: false }).waitFor();
    await emit(page, [0x90, 60, 100]);
    await learn.getByText("1 message captured", { exact: true }).waitFor();
    await page.evaluate(() => window.unplugInput());
    await status.getByText("The selected MIDI input disconnected. Review the messages captured so far.").waitFor();
    assert.equal(await learn.getByLabel("MIDI input").inputValue(), "");
    assert.equal(await learn.getByRole("option", { name: "No MIDI inputs" }).count(), 1);
    await learn.getByText("[2][PC][3][-] [SysEx][0x7E][0x7F][0x06][0x01][END]", { exact: true }).waitFor();
    await button("Replace commands").click();
    assert.equal(await commands.inputValue(), "[1][NT][60][100]");
    await page.getByText("Replaced commands for switch 1.", { exact: true }).waitFor();

    await page.getByRole("button", { name: "Learn MIDI" }).click();
    await status.getByText("Connect a MIDI controller or enable a virtual MIDI port.").waitFor();
    assert.equal(await learn.getByRole("button", { name: "Start capture" }).isDisabled(), true);
    await button("Cancel").click();
    assert.equal(await learn.isVisible(), false);
    assert.deepEqual(errors, []);
    console.log("MIDI Learn browser checks passed.");
  } finally {
    await browser.close();
  }
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
