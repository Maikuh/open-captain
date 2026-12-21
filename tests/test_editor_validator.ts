import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { captainModels as models } from "../editor/lib/models.ts";
import { captainValidator, type SimulationView } from "../editor/lib/validator.ts";

async function main() {
  const root = join(import.meta.dirname, "..");
  const validate = await captainValidator;
  assert(validate, "The firmware validator failed to load.");
  const fixtures = [
    ...["supersetup", "kemper-player", "tap-tempo", "midi-feedback"]
      .map((directory) => join(root, "examples", directory, "page0.txt")),
    join(root, "examples", "page-picker", "page0.txt"),
    join(root, "examples", "page-picker", "page1.txt"),
    ...process.argv.slice(2),
  ];
  for (const path of fixtures) {
    const result = validate(readFileSync(path, "utf8"));
    assert.deepEqual(result, { valid: true, diagnostics: [] }, path);
  }

  const starters: [string, string, string | null][] = [
    ["10s", "12345ABCDE", null], ["lite8", "1234ABCD", null], ["mini6", "123ABC", "B"], ["nano4", "12AB", "B"],
    ["duo", "21", "1"], ["one", "1", "1"], ["expsw", "1234", null],
  ];
  for (const [id, switches, menuKey] of starters) {
    models.select(id);
    const model = models.current();
    const text = models.starter(model);
    assert.deepEqual(validate(text), { valid: true, diagnostics: [] }, id);
    assert.equal([...text.matchAll(/^\[key([1-5A-E])\]$/gm)].map((match) => match[1]).join(""), switches);
    if (menuKey) {
      const section = text.split("[key" + menuKey + "]\n")[1].split("\n\n")[0];
      assert.match(section, /long1 = \[menu\]/);
      assert.match(section, /short_up1 = \[1\]\[PC\]/);
    } else assert.match(text, /encoder_press = \[page_picker\]/);
  }
  assert.equal(models.label(models.current(), "3"), "CH2 tip");
  assert.ok(models.current().encoderOnly && !models.current().segmented);
  models.select("one");
  assert.equal(models.label(models.current(), "1"), "KEY0");
  assert.deepEqual(models.unavailableKeys(models.current(), new Map([
    ["globalsetup", 1], ["key1", 3], ["key2", 5], ["keya", 8], ["unknown", 10],
  ])), [{ key: "2", line: 5 }, { key: "A", line: 8 }]);
  models.select("mini6");
  assert.deepEqual(models.unavailableKeys(models.current(), new Map([["keyc", 1], ["keyd", 7]])),
    [{ key: "D", line: 7 }]);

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
  const program = (value: number, setting = "") => validate(
    "[key1]\nshort_dw1 = [1][CC][80][1] [1][PC][" + value + "][-]\n[GlobalSetup]\n" + setting);
  assert.deepEqual(program(127).diagnostics, []);
  assert.deepEqual(program(200, "pc_bank_select = [2]").diagnostics, []);
  assert.deepEqual(program(623, "kemper_player = [on]").diagnostics, []);
  const clamped = program(200);
  assert.equal(clamped.valid, true);
  assert.deepEqual(clamped.diagnostics.map(({ line, warning }) => [line, warning]), [[2, true]]);
  assert.match(clamped.diagnostics[0].message, /above this page's limit/);
  assert.equal(validate("page_load_cc = [off]").valid, true);
  assert.equal(validate("page_load_cc = [0][102][1]").valid, false);
  assert.equal(validate("page_load_cc = [1][102][128]").valid, false);
  assert.equal(validate("page_load_cc = [1][102][1][2]").valid, false);
  assert.equal(validate("encoder_press = [midi]").valid, true);
  assert.equal(validate("encoder_press = [page_picker]").valid, true);
  assert.equal(validate("encoder_press = [toggle]").valid, false);
  assert.deepEqual(validate("[keyB]\nlong1 = [menu]"), { valid: true, diagnostics: [] });
  const hid = (keys: string) => validate("[key1]\nshort_dw1 = [HID][send]" + keys + "[END]");
  assert.deepEqual(hid("[ctrl][0]['9'][PN_1]"), { valid: true, diagnostics: [] });
  for (const invalid of ["[10]", "['10']", "['A']", "['1]", "[1']"]) {
    assert.equal(hid(invalid).valid, false, invalid);
  }
  const navigationPage = [
    "[key5]", "keytimes = [2]", "short_dw1 = [preset][value_inc]",
    "short_up1 = [preset][value_dec]", "long2 = [preset][0x0C]",
    "long_up2 = [preset][40] [preset][value_inc]",
    "short_dw3 = [preset][44]",
    "[keyE]", "short_dw1 = [preset][7] [preset][value_dec]",
  ].join("\n");
  const link = (key: number, step: number, event: number, target: number | null, missing: number | null = null) => ({ key, step, event, target, missing });
  assert.deepEqual(validate(navigationPage, 99, [0, 7, 12, 99]).links, [
    link(4, 1, 0, 0), link(4, 1, 2, 12), link(4, 2, 1, 12),
    link(4, 2, 3, null, 40), link(4, 2, 3, 0), link(9, 1, 0, 0),
  ]);
  assert.deepEqual(validate("[keyE]\nshort_up1 = [preset][value_dec]", 0, [0, 99]).links,
    [link(9, 1, 2, 99)]);
  assert.deepEqual(validate("[keyE]\nshort_up1 = [preset][value_inc]", 0, [0]).links,
    [link(9, 1, 2, null)]);
  assert.deepEqual(validate("[keyE]\nshort_up1 = [preset][99] [preset][0]", 0, [0, 99]).links,
    [link(9, 1, 2, 0)]);
  assert.equal(validate("[key1]\nfeedback = [CC][1][32][0][0]").valid, false);
  assert.equal(validate("[key1]\nfeedback = [PC][17][3]").valid, false);
  assert.equal(validate("[key1]\nfeedback = [PC][16][127][0]").valid, false);

  let view!: SimulationView;
  const sent: number[][] = [];
  const sim = validate.simulate(0, new Map([
    [0, "[GlobalSetup]\npage_name=[Scenes]\nledbright=[100]\n[key1]\nkeytimes=[2]\n"
      + "ledcolor1=[0xaabbcc]\nshort_dw1=[1][NT][60][127]\nshort_up1=[1][NT][60][0]\n"
      + "long2=[1][CC][80][127]\nlong_up2=[preset][1]"],
    [1, "[GlobalSetup]\npage_name=[Stomps]\npage_load_cc=[1][32][1]"],
  ]), 1, 0, (port, data) => sent.push([port, ...data]), (next) => { view = next; });
  assert.equal(view.name, "Scenes");
  sim.gesture(0, 0);
  assert.deepEqual(sent, [[0, 0x90, 60, 127], [1, 0x90, 60, 127], [0, 0x90, 60, 0], [1, 0x90, 60, 0]]);
  assert.equal(view.leds[0], 0xaabbcc);
  // Validation can run while the simulation owns a snapshot of the open presets.
  validate("[key1]\nshort_dw1=[preset][99]", 0, [0, 99]);
  sim.gesture(0, 2);
  assert.deepEqual(sent.at(-1), [1, 0xb0, 80, 127]);
  assert.equal(view.held, 1);
  sim.gesture(0, 3);
  assert.equal(view.name, "Stomps");
  assert.deepEqual(sent.at(-1), [1, 0xb0, 32, 1]);
  // The Lite 8 has no E, so D goes back in its encoder menu.
  const lite = validate.simulate(0, new Map([[0, "[GlobalSetup]\npage_name=[Lite]\n[key1]\nlong1=[menu]\n[keyD]\nshort_dw1=[1][CC][80][127]"]]),
    (1 << 0) | (1 << 8), 0, () => {}, (next) => { view = next; }, 1 << 8);
  lite.gesture(0, 2);
  lite.gesture(0, 3);
  assert.notEqual(view.menu, 0);
  lite.gesture(8, 0);
  assert.equal(view.menu, 0);
  console.log("Firmware validator and simulator checked " + fixtures.length + " presets, seven model starters, and gestures.");
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
