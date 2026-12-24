import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { join, relative } from "node:path";
import { captainModels as models } from "../editor/lib/models.ts";
import { captainPageText as pageText } from "../editor/lib/page-text.ts";
import { captainValidator, type SourceValue, type Validator } from "../editor/lib/validator.ts";

// The editor renders from the firmware's page model but still edits lines it finds with
// captainPageText. Both must read the shipped presets the same way.
function presets(directory: string): string[] {
  return readdirSync(directory, { withFileTypes: true }).flatMap((entry) => {
    const path = join(directory, entry.name);
    if (entry.isDirectory()) return presets(path);
    return /^page\d+\.txt$/i.test(entry.name) ? [path] : [];
  });
}

function firstToken(tokens: string) {
  return /^\[([^\]]*)\]/.exec(tokens)?.[1].trim() ?? "";
}

function sameValue(text: string, firmware: string) {
  if (/^(?:on|off)$/.test(firmware)) return (/^(?:on|1)$/i.test(text) ? "on" : "off") === firmware;
  if (/^\d+$/.test(firmware)) return Number(text) === Number(firmware);
  return text.toLowerCase() === firmware.toLowerCase();
}

function checkParity(name: string, text: string, validate: Validator) {
  const model = validate.read(text);
  const page = pageText.parse(text);
  assert(model?.valid, name);

  const recognized = /^(?:globalsetup|key[1-5a-e])$/;
  const textSections = [...page.sections].filter(([section, line]) => line && recognized.test(section));
  assert.deepEqual(new Map(textSections), model.sections, name + " sections");

  const textLines = [...page.properties].filter(([id]) => recognized.test(id.split("/")[0]))
    .flatMap(([id, entries]) => entries.map(({ index }) => index + 1 + " " + id)).sort();
  const firmwareLines = model.lines.map(({ line, section, setting }) => line + " " + section + "/" + setting).sort();
  assert.deepEqual(textLines, firmwareLines, name + " setting lines");

  const tokens = (id: string) => (page.properties.get(id) || []).map((entry) => entry.tokens).filter(Boolean).join(" ");
  const last = (id: string) => page.properties.get(id)?.at(-1)?.tokens;
  const join = (lines: SourceValue[] = []) => lines.map(({ value }) => value).filter(Boolean).join(" ");
  for (const [setting, value] of model.settings) {
    const written = last("globalsetup/" + setting);
    if (written === undefined) continue;
    const shown = /^page_(?:load|select)_cc$/.test(setting) ? written.replace(/\s+/g, "") : firstToken(written);
    assert(sameValue(shown, value), name + " " + setting + ": " + written + " vs " + value);
  }
  for (const [setting, lines] of model.expression) assert.equal(join(lines), tokens("globalsetup/" + setting), name + " " + setting);
  model.keys.forEach((key, index) => {
    const section = "key" + "12345abcde"[index];
    assert.equal(String(key.steps), firstToken(last(section + "/keytimes") ?? "[1]"), name + " " + section + " keytimes");
    assert.equal(key.ledMode, firstToken(last(section + "/ledmode") ?? "[normal]").toLowerCase(), name + " " + section + " ledmode");
    for (const [setting, event] of key.events) {
      assert.equal(join(event.commands), tokens(section + "/" + setting), name + " " + section + "/" + setting);
      const label = last(section + "/" + setting + "_name");
      assert.equal(event.name ?? undefined, label === undefined ? undefined : firstToken(label), name + " " + section + "/" + setting + "_name");
    }
    for (const [color, { value }] of key.colors) assert.equal(value, last(section + "/ledcolor" + color), name + " " + section + "/ledcolor" + color);
  });
}

async function main() {
  const root = join(import.meta.dirname, "..");
  const validate = await captainValidator;
  assert(validate, "The firmware validator failed to load.");
  const files = presets(join(root, "examples"));
  for (const path of files) checkParity(relative(root, path), readFileSync(path, "utf8"), validate);
  const ids = models.models.map(({ id }) => id);
  for (const id of ids) {
    models.select(id);
    checkParity(id + " starter", models.starter(models.current()), validate);
  }

  // Spellings the firmware reads differently from a plain text match.
  const model = validate.read("[key6]\nshort_up1 = [1][PC][2]\n[KEY1]\nshort_up01 = [1][PC][3][-]\nledcolor01 = [0xff0000]\n" +
    "keytimes = [11]\nshort_up1_name = [First]\nshort_up1_name = [unclosed\n");
  assert(model);
  assert.deepEqual([...model.sections], [["key1", 3]]);
  assert.deepEqual(model.keys[0].events.get("short_up1"), { program: true, name: "First",
    commands: [{ line: 4, value: "[1][PC][3][-]" }] });
  assert.deepEqual(model.keys[0].colors.get(1), { line: 5, value: "[0xff0000]" });
  assert.equal(model.keys[0].steps, 1);

  const lights = validate.read("[key1]\nledanim0 = [spin]\nledanim2 = [FLASH][ beat ]\nledanim3 = [off]\n");
  assert.deepEqual([...lights!.keys[0].settings], [["ledanim0", "[spin][500]"], ["ledanim2", "[flash][beat]"]]);
  const switches = validate.read("[keyA]\nfeedback2 = [CC][2][22][0][127]\nfeedback4 = [pc][1][5]\nledreset = [SELECT3]\n" +
    "ledgesture = [short][long][long]\nledcontrol = [host]\nledmode = [momentary]\n")!.keys[5];
  assert.equal(switches.ledMode, "momentary");
  assert.deepEqual(Object.fromEntries(switches.settings), { feedback2: "[cc][2][22][0][127]", feedback4: "[pc][1][5]",
    ledreset: "[select3]", ledgesture: "[short][long][long]", ledcontrol: "[host]" });
  console.log("Editor text lines match the firmware page model for " + files.length + " presets and " + ids.length + " starters.");
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
