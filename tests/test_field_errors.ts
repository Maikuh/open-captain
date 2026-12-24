import assert from "node:assert/strict";
import { feedbackSourceError, nameError, pageLoadCcError, pageSelectCcError } from "../editor/lib/field-errors.ts";

assert.equal(nameError("a".repeat(31)), "");
assert.notEqual(nameError("a".repeat(32)), "");
assert.equal(nameError("é".repeat(15)), "");
assert.notEqual(nameError("é".repeat(16)), "");
for (const accepted of ["", " ", "[off]", "[1][102][0]", "[16][127][127]", " [1] [0x66] [0] "]) {
  assert.equal(pageLoadCcError(accepted), "", accepted);
}
for (const rejected of ["1,102,0", "[0][102][0]", "[17][1][1]", "[1][128][0]", "[1][102]", "[1][102][0][1]", "[a][b][c]"]) {
  assert.notEqual(pageLoadCcError(rejected), "", rejected);
}
for (const accepted of ["", "[off]", "[CC][1][22][0][127]", "[pc][16][5]"]) assert.equal(feedbackSourceError(accepted), "", accepted);
for (const rejected of ["[CC][1][22]", "[CC][1][22][5][5]", "[PC][0][5]", "[CCSteps][1][2][3]", "[CC][1][200][0][127]"]) {
  assert.notEqual(feedbackSourceError(rejected), "", rejected);
}
assert.equal(pageSelectCcError("[1][64]"), "");
assert.notEqual(pageSelectCcError("[1][64][0]"), "");
console.log("Field checks passed.");
