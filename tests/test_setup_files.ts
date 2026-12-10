import assert from "node:assert/strict";
import { planRestore, setupPath, setupUsage, volumeDataBytes } from "../editor/lib/setup-files.ts";

for (const path of ["supersetup/page0.txt", "supersetup/page99.txt", "timeengine/timetrack1.txt"]) {
  assert.equal(setupPath(path.toUpperCase()), path);
}
for (const path of ["OPENCP.ID", "EXPCAL1.BIN", "SETTINGS.BIN", "SETTINGS.BAK", "MCLOCK.BAK", "WIRELESS.BIN", "JACK1.BIN", "JACK2.BAK"]) {
  assert.equal(setupPath(path.toLowerCase()), path);
}
for (const path of ["supersetup/page100.txt", "supersetup/page01.txt", "timeengine/timetrack0.txt",
  "JACK3.BIN", "MCLOCK.TMP", "SETTINGS.TMP", "VOLUME.ID", "notes.txt"]) {
  assert.equal(setupPath(path), null, path);
}

const bytes = (text: string) => new TextEncoder().encode(text);
const plan = planRestore(
  new Map([["OPENCP.ID", bytes("OPEN1\n")], ["JACK1.BIN", bytes("a")], ["supersetup/page0.txt", bytes("x")]]),
  new Map([["OPENCP.ID", bytes("OPEN1\n")], ["JACK1.BIN", bytes("b")], ["JACK2.BIN", bytes("c")]]),
);
assert.deepEqual(plan.changes, [
  { path: "JACK1.BIN", action: "Replace" },
  { path: "JACK2.BIN", action: "Add" },
  { path: "supersetup/page0.txt", action: "Remove" },
]);
assert.equal(plan.unchanged, 0);
// Restoring a backup from before the combined settings file drops it, so the old files apply.
assert.deepEqual(planRestore(
  new Map([["OPENCP.ID", bytes("OPEN1\n")], ["SETTINGS.BIN", bytes("s")]]),
  new Map([["OPENCP.ID", bytes("OPEN1\n")], ["MCLOCK.BIN", bytes("m")]]),
).changes, [{ path: "MCLOCK.BIN", action: "Add" }, { path: "SETTINGS.BIN", action: "Remove" }]);

assert.equal(volumeDataBytes(64), 117 * 512);
assert.equal(volumeDataBytes(512), 1000 * 512);
// Two fixed clusters, two folders of one cluster, and each file rounded up to whole clusters.
assert.equal(setupUsage([]), 4 * 512);
assert.equal(setupUsage([["OPENCP.ID", new Uint8Array(6)], ["supersetup/page0.txt", new Uint8Array(513)]]), 7 * 512);
// 58 KiB of page bytes fit in 64 KiB of files but not on the RAM drive.
const pages = Array.from({ length: 58 }, (_, slot) => ["supersetup/page" + slot + ".txt", new Uint8Array(1024)] as [string, Uint8Array]);
assert.ok(setupUsage(pages) > volumeDataBytes(64));

console.log("Setup file paths, restore plans, and drive usage checked.");
