const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const { join } = require("node:path");
const { runInThisContext } = require("node:vm");

async function main() {
  const root = join(__dirname, "..");
  for (const file of ["validator-wasm.js", "validator.js"]) {
    runInThisContext(readFileSync(join(root, "editor", file), "utf8"), { filename: file });
  }
  const validate = await runInThisContext("captainValidator");
  assert.equal(typeof validate, "function");
  const fixtures = [
    ...["supersetup", "kemper-player", "tap-tempo", "midi-feedback"]
      .map((directory) => join(root, "examples", directory, "page0.txt")),
    ...process.argv.slice(2),
  ];
  for (const path of fixtures) {
    const result = validate(readFileSync(path, "utf8"));
    assert.deepEqual(result, { valid: true, diagnostics: [] }, path);
  }

  const mixed = validate([
    "\uFEFF[GlobalSetup]", "custom = [okay]", "screenbright = [110]",
    "[keyE]", "short_up1 = [1][CC][80][128]", "short_dw1 = [SysEx][1]",
    "[key1", "missing assignment", "# hidden\0byte", "#" + "é".repeat(1024),
  ].join("\r\n"));
  assert.equal(mixed.valid, false);
  assert.deepEqual(mixed.diagnostics.map(({ line, setting, warning }) => [line, setting, warning]), [
    [2, "custom", true], [3, "screenbright", false], [5, "short_up1", false],
    [6, "short_dw1", false], [7, "", false], [8, "", false], [9, "", false], [10, "", false],
  ]);
  assert.match(mixed.diagnostics[2].message, /Invalid command/);
  assert.match(mixed.diagnostics[6].message, /null byte/);
  assert.match(mixed.diagnostics[7].message, /2,047-byte/);

  const command = "short_dw1 = [1][CC][80][1]\n";
  assert.equal(validate("[key1]\n" + command.repeat(768)).valid, true);
  const capacity = validate("[key1]\n" + command.repeat(769));
  assert.equal(capacity.valid, false);
  assert.equal(capacity.diagnostics[0].line, 770);
  assert.match(capacity.diagnostics[0].message, /capacity/);

  const payload = "short_dw1 = [SysEx]" + "[1]".repeat(62) + "[END]\n";
  assert.equal(validate("[key1]\n" + payload.repeat(127)).valid, true);
  assert.match(validate("[key1]\n" + payload.repeat(128)).diagnostics[0].message, /capacity/);
  assert.equal(validate("# " + "a".repeat(512 * 1024)).valid, false);
  const unknown = validate("future_value = [1]");
  assert.equal(unknown.valid, true);
  assert.equal(unknown.diagnostics[0].warning, true);
  console.log("Firmware validator checked " + fixtures.length + " presets and edge cases.");
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
