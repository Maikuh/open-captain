import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { firmwareFromDrive, firmwareFromPort, installGuide, readIdentity } from "../editor/lib/installation.ts";
import { captainModels } from "../editor/lib/models.ts";
import { makeZipArchive, readZipDirectory } from "../editor/lib/zip.ts";

const port = (name: string | null, manufacturer: string | null = null) => firmwareFromPort({ name, manufacturer });
assert.equal(port("Open Captain MIDI"), "open-captain");
assert.equal(port("PaintAudio MIDI"), "stock");
assert.equal(port("MIDI", "PaintAudio"), "stock");
assert.equal(port("CircuitPython usb_midi.ports[0]"), "circuitpython");
assert.equal(port("Scarlett 2i2"), null);
assert.equal(port(null), null);

assert.equal(firmwareFromDrive(["OPENCP.ID", "supersetup"]), "open-captain");
assert.equal(firmwareFromDrive(["supersetup", "geeksetup"]), "stock");
assert.equal(firmwareFromDrive(["boot_out.txt", "supersetup"]), "circuitpython");
assert.equal(firmwareFromDrive(["Documents"]), null);

const reply = (text: string) => Uint8Array.from([0xf0, 0x7d, 0x4f, 0x43, 7, ...new TextEncoder().encode(text), 0xf7]);
assert.deepEqual(readIdentity(reply("Lite 8;0.2.34;RAM trial")), { model: "Lite 8", version: "0.2.34", install: "RAM trial" });
assert.equal(readIdentity(Uint8Array.of(0xf0, 0x7d, 0x4f, 0x43, 2, 0, 0xf7)), null);

// Every help link must exist in the recovery guide.
const guideText = readFileSync(join(import.meta.dirname, "../site/content/docs/docs/recovery.md"), "utf8");
const anchors = new Set(Array.from(guideText.matchAll(/^#+ (.+)$/gm), ([, title]) =>
  title.toLowerCase().replace(/[^\p{L}\p{N} _-]/gu, "").replaceAll(" ", "-")));
for (const model of captainModels.models) {
  for (const from of ["stock", "circuitpython", "open-captain"] as const) {
    const guide = installGuide(model, from);
    assert(anchors.has(guide.help), model.id + " " + from + ": " + guide.help);
    assert.equal(guide.persistent, model.id === "10s");
    assert.equal(guide.file, "open_captain_" + model.id + (guide.persistent ? "" : "_ram_trial") + ".uf2");
    assert.equal(new Set(guide.bootloader).size, guide.bootloader.length);
  }
}

const archive = makeZipArchive([{ name: "license/许可.txt", bytes: Uint8Array.of(1, 2) }, { name: "a.txt", bytes: Uint8Array.of(3) }]);
const entries = readZipDirectory(await archive.arrayBuffer());
assert.deepEqual(entries.map(({ name }) => name), ["license/许可.txt", "a.txt"]);
assert.deepEqual(await entries[0].read(), Uint8Array.of(1, 2));
console.log("Firmware detection and install steps checked.");
