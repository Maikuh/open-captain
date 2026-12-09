import assert from "node:assert/strict";
import { planRestore, setupPath } from "../editor/lib/setup-files.ts";

for (const path of ["supersetup/page0.txt", "supersetup/page99.txt", "timeengine/timetrack1.txt"]) {
  assert.equal(setupPath(path.toUpperCase()), path);
}
for (const path of ["OPENCP.ID", "EXPCAL1.BIN", "MCLOCK.BAK", "WIRELESS.BIN", "JACK1.BIN", "JACK2.BAK"]) {
  assert.equal(setupPath(path.toLowerCase()), path);
}
for (const path of ["supersetup/page100.txt", "supersetup/page01.txt", "timeengine/timetrack0.txt",
  "JACK3.BIN", "MCLOCK.TMP", "VOLUME.ID", "notes.txt"]) {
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

console.log("Setup file paths and restore plans checked.");
