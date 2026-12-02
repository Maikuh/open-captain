"use strict";

const byId = (id) => document.getElementById(id);
const source = byId("source");
const slot = byId("page-slot");
const status = byId("status");
const fileInput = byId("page-file");
const fileControls = [byId("new-page"), byId("open-page"), byId("download")];
const gesture = byId("gesture");
const cycleStep = byId("cycle-step");
const keyTimes = byId("key-times");
const ledMode = byId("led-mode");
const ledIdle = byId("led-idle");
const ledStep = byId("led-step");
const actionName = byId("action-name");
const commands = byId("commands");
const globalControls = [...document.querySelectorAll("[data-setting]")];
const keyNames = [..."12345ABCDE"];
const gestures = [...gesture.options].map((option) => option.value);
const defaultPage = "[GlobalSetup]\npage_name = [MIDI]\n";
const validationSummary = byId("validation-summary");
const diagnosticsList = byId("diagnostics");
let selectedKey = "1";
let savedText = defaultPage;

function readPage(text) {
  const lines = text.split("\n");
  const properties = new Map();
  const sections = new Map([["globalsetup", 0]]);
  let section = "globalsetup";
  for (const [index, line] of lines.entries()) {
    const content = line.trim();
    if (!content || /^(?:#|;|\/\/)/.test(content)) continue;
    if (content.startsWith("[")) {
      const header = /^\[([^\]]+)\]/.exec(content);
      section = header ? header[1].toLowerCase() : "";
      sections.set(section, index + 1);
      continue;
    }
    const setting = /^([^=]+?)\s*=\s*(.*)$/.exec(content);
    if (!setting) continue;
    const id = section + "/" + setting[1].toLowerCase();
    const pieces = /^((?:\[[^\]]*\]\s*)*)(.*)$/.exec(setting[2]);
    const entry = { index, key: setting[1], tokens: pieces[1].trim(), tail: pieces[2] };
    if (!properties.has(id)) properties.set(id, []);
    properties.get(id).push(entry);
  }
  return { lines, properties, sections };
}

function scalar(page, section, name, fallback = "") {
  const entry = page.properties.get(section + "/" + name)?.at(-1);
  return entry?.tokens.match(/^\[([^\]]*)\]/)?.[1].trim() ?? fallback;
}

function commandList(page, section, name) {
  return (page.properties.get(section + "/" + name) || [])
    .map((entry) => entry.tokens).filter(Boolean).join(" ");
}

function setProperty(section, name, value, list = false) {
  const page = readPage(source.value);
  const entries = page.properties.get(section + "/" + name) || [];
  const last = entries.at(-1);
  if (last) {
    if (list) {
      for (const entry of entries.slice(0, -1)) {
        page.lines[entry.index] = /^(?:#|;|\/\/)/.test(entry.tail) ? entry.tail : "";
      }
    }
    const comment = /^(?:#|;|\/\/)/.test(last.tail) ? " " + last.tail : "";
    page.lines[last.index] = last.key + " = " + value + comment;
  } else if (value) {
    const index = page.sections.get(section);
    const setting = name + " = " + value;
    if (index !== undefined) page.lines.splice(index, 0, setting);
    else {
      if (page.lines.at(-1) !== "") page.lines.push("");
      page.lines.push("[key" + section.at(-1).toUpperCase() + "]", setting, "");
    }
  }
  const updated = page.lines.join("\n");
  if (source.value !== updated) clearValidation();
  source.value = updated;
  setStatus(source.value === savedText ? "" : "Changes ready to download.");
  renderSummary(readPage(source.value));
}

function setStatus(message, error = false) {
  status.textContent = message;
  status.toggleAttribute("data-error", error);
}

function fileName() {
  return "page" + Number(slot.value) + ".txt";
}

function switchSection() {
  return "key" + selectedKey.toLowerCase();
}

function actionSetting() {
  return gesture.value + cycleStep.value;
}

function stepCount(page, section) {
  const count = Number(scalar(page, section, "keytimes", "1"));
  return Number.isInteger(count) && count >= 1 && count <= 10 ? count : 1;
}

function assignmentSummary(page, key) {
  const section = "key" + key.toLowerCase();
  let hasCommands = false;
  for (let step = 1; step <= stepCount(page, section); step += 1) {
    for (const event of gestures) {
      const name = event + step;
      const label = scalar(page, section, name + "_name");
      if (label) return label;
      if (commandList(page, section, name)) hasCommands = true;
    }
  }
  return hasCommands ? "Assigned" : "";
}

function previewProgram(page) {
  const global = "globalsetup";
  const mode = scalar(page, global, "display_mode", "auto").toLowerCase();
  if (mode === "action") return null;
  if (mode === "auto" && !isOn(scalar(page, global, "kemper_player"))) {
    const hasProgram = keyNames.some((key) => {
      const section = "key" + key.toLowerCase();
      for (let step = 1; step <= stepCount(page, section); step += 1) {
        if (gestures.some((event) => /\[\s*(?:[1-9]|1[0-6])\s*\]\s*\[\s*PC\s*\]/i
          .test(commandList(page, section, event + step)))) return true;
      }
      return false;
    });
    if (!hasProgram) return null;
  }
  const start = scalar(page, global, "pc_open_num", scalar(page, global, "pc_opennum", "0"));
  const program = Number(start) || 0;
  const offset = Number(scalar(page, global, "display_bank_offset", "0")) || 0;
  const group = /^abc([1-9]|10)$/i.exec(scalar(page, global, "display_number_abc"));
  if (!group) return String(program + offset).padStart(3, "0");
  const width = Number(group[1]);
  return String(Math.floor(program / width) + offset) + String.fromCharCode(65 + program % width);
}

const switchButtons = new Map(keyNames.map((key) => {
  const button = document.createElement("button");
  button.type = "button";
  button.className = "footswitch";
  const caption = document.createElement("small");
  button.append(key, caption);
  button.addEventListener("click", () => {
    selectedKey = key;
    renderSwitch(readPage(source.value), 1);
  });
  return [key, button];
}));
byId("switches").append(...switchButtons.values());

function renderSummary(page) {
  byId("switch-focus").textContent = "Switch " + selectedKey;
  for (const [key, button] of switchButtons) {
    const label = assignmentSummary(page, key);
    button.lastElementChild.textContent = label;
    button.setAttribute("aria-label", "Switch " + key + (label ? ", " + label : ""));
    button.setAttribute("aria-pressed", String(key === selectedKey));
  }
  const lcd = byId("lcd");
  const name = scalar(page, "globalsetup", "page_name", "MIDI") || "Page " + Number(slot.value);
  const program = previewProgram(page);
  const label = program ?? scalar(page, switchSection(), actionSetting() + "_name");
  lcd.dataset.theme = scalar(page, "globalsetup", "display_theme", "classic").toLowerCase();
  byId("lcd-page").textContent = name;
  byId("lcd-action").textContent = label;
  byId("lcd-expression").hidden = !isOn(scalar(page, "globalsetup", "display_expression", "on"));
  const readout = program === null ? "action name" : "program";
  lcd.setAttribute("aria-label", name + (label ? ", " + readout + " " + label : "") + ", " + lcd.dataset.theme + " theme");
}

function renderSwitch(page, step = Number(cycleStep.value) || 1) {
  const section = switchSection();
  const count = stepCount(page, section);
  keyTimes.value = count;
  ledMode.value = scalar(page, section, "ledmode", "normal").toLowerCase();
  const steps = Array.from({ length: count }, (_, index) => new Option(String(index + 1), index + 1));
  cycleStep.replaceChildren(...steps);
  cycleStep.value = Math.min(step, count);
  const name = actionSetting();
  actionName.value = scalar(page, section, name + "_name");
  commands.value = commandList(page, section, name);
  ledIdle.value = page.properties.get(section + "/ledcolor0")?.at(-1)?.tokens ?? "";
  ledStep.value = page.properties.get(section + "/ledcolor" + cycleStep.value)?.at(-1)?.tokens ?? "";
  ledIdle.setCustomValidity("");
  ledStep.setCustomValidity("");
  renderSummary(page);
}

function isOn(value) {
  return /^(?:on|1)$/i.test(value);
}

function renderPage() {
  const page = readPage(source.value);
  for (const input of globalControls) {
    const value = scalar(page, "globalsetup", input.dataset.setting, input.dataset.default);
    if (input.type === "checkbox") input.checked = isOn(value);
    else if (input.type === "number") input.value = Number(value);
    else if (input instanceof HTMLSelectElement) input.value = value.toLowerCase();
    else input.value = value;
  }
  renderSwitch(page);
}

for (const input of globalControls) {
  input.addEventListener("change", () => {
    if (!input.reportValidity()) return;
    const value = input.type === "checkbox" ? (input.checked ? "on" : "off") : input.value.trim();
    setProperty("globalsetup", input.dataset.setting, "[" + value + "]");
  });
}

gesture.addEventListener("change", () => renderSwitch(readPage(source.value)));
cycleStep.addEventListener("change", () => renderSwitch(readPage(source.value)));
slot.addEventListener("change", () => renderSummary(readPage(source.value)));
ledMode.addEventListener("change", () => setProperty(switchSection(), "ledmode", "[" + ledMode.value + "]"));
keyTimes.addEventListener("change", () => {
  if (!keyTimes.reportValidity()) return;
  setProperty(switchSection(), "keytimes", "[" + keyTimes.value + "]");
  renderSwitch(readPage(source.value));
});
actionName.addEventListener("change", () => {
  if (!actionName.reportValidity()) return;
  const label = actionName.value.trim();
  setProperty(switchSection(), actionSetting() + "_name", label ? "[" + label + "]" : "[]");
});

for (const input of [ledIdle, ledStep]) {
  input.addEventListener("change", () => {
    const colors = input.value.trim();
    const valid = !colors || /^(?:\[\s*0x[0-9a-f]{1,6}\s*\]\s*){1,3}$/i.test(colors);
    input.setCustomValidity(valid ? "" : "Use one to three bracketed RGB values, such as [0x287BFF].");
    if (!input.reportValidity()) return;
    const index = input === ledIdle ? "0" : cycleStep.value;
    setProperty(switchSection(), "ledcolor" + index, colors || "[0x000000]");
  });
}

function commitCommands() {
  const text = commands.value.replace(/\s*\n\s*/g, " ").trim();
  commands.value = text;
  setProperty(switchSection(), actionSetting(), text, true);
}
commands.addEventListener("change", commitCommands);
for (const button of document.querySelectorAll("[data-command]")) {
  button.addEventListener("click", () => {
    commands.value = [commands.value.trim(), button.dataset.command].filter(Boolean).join(" ");
    commitCommands();
    commands.focus();
  });
}

source.addEventListener("input", () => {
  clearValidation();
  renderPage();
  setStatus(source.value === savedText ? "" : "Changes ready to download.");
});

function mayReplacePage() {
  return source.value === savedText || window.confirm("Discard the changes to this page?");
}

function loadText(text, pageNumber) {
  clearValidation();
  source.value = text;
  savedText = source.value;
  slot.value = pageNumber;
  selectedKey = "1";
  gesture.value = "short_dw";
  cycleStep.value = "";
  renderPage();
}

byId("new-page").addEventListener("click", () => {
  if (!mayReplacePage()) return;
  loadText(defaultPage, 0);
  setStatus("New page.");
});

byId("open-page").addEventListener("click", () => fileInput.click());
fileInput.addEventListener("change", async () => {
  const [file] = fileInput.files;
  fileInput.value = "";
  if (!file || !mayReplacePage()) return;
  for (const control of fileControls) control.disabled = true;
  try {
    if (file.size > 512 * 1024) throw new Error("A page must fit on the 512 KiB setup drive.");
    const text = new TextDecoder("utf-8", { fatal: true }).decode(await file.arrayBuffer());
    const number = /^page(\d{1,2})\.txt$/i.exec(file.name)?.[1] ?? 0;
    loadText(text, Number(number));
    setStatus("Opened " + file.name + ".");
  } catch (error) {
    setStatus(error instanceof TypeError ? "Open a UTF-8 page text file." : error.message, true);
  } finally {
    for (const control of fileControls) control.disabled = false;
  }
});

function clearValidation() {
  validationSummary.textContent = "";
  diagnosticsList.replaceChildren();
  diagnosticsList.hidden = true;
  source.removeAttribute("aria-invalid");
  source.removeAttribute("aria-describedby");
}

function showSourceLine(number) {
  const lines = source.value.split("\n");
  const start = lines.slice(0, number - 1).reduce((offset, line) => offset + line.length + 1, 0);
  source.closest("details").open = true;
  source.focus();
  source.setSelectionRange(start, start + (lines[number - 1]?.length ?? 0));
}

function showValidation({ valid, diagnostics }) {
  clearValidation();
  const warnings = diagnostics.filter((diagnostic) => diagnostic.warning).length;
  const errors = diagnostics.length - warnings;
  const counts = [
    errors ? errors + (errors === 1 ? " error" : " errors") : "",
    warnings ? warnings + (warnings === 1 ? " warning" : " warnings") : "",
  ].filter(Boolean);
  validationSummary.textContent = counts.length ? counts.join(", ") + "." : "Page accepted by the firmware parser.";
  if (!valid && diagnostics.some((diagnostic) => diagnostic.line && !diagnostic.warning)) {
    source.setAttribute("aria-invalid", "true");
    source.setAttribute("aria-describedby", "validation-summary");
  }
  for (const { line, setting, message, warning } of diagnostics.slice(0, 40)) {
    const entry = document.createElement("li");
    entry.toggleAttribute("data-warning", Boolean(warning));
    if (line) {
      const jump = document.createElement("button");
      jump.type = "button";
      jump.textContent = "Line " + line;
      jump.addEventListener("click", () => showSourceLine(line));
      entry.append(jump);
    }
    if (setting) {
      const name = document.createElement("code");
      name.textContent = setting;
      entry.append(name, " ");
    }
    entry.append(message);
    diagnosticsList.append(entry);
  }
  if (diagnostics.length > 40) {
    const more = document.createElement("li");
    more.textContent = (diagnostics.length - 40) + " more diagnostics. Fix the lines above and check again.";
    diagnosticsList.append(more);
  }
  diagnosticsList.hidden = !diagnostics.length;
}

function exportText(text) {
  return text.endsWith("\n") ? text : text + "\n";
}

async function checkPage() {
  const validate = await captainValidator;
  const result = validate ? validate(exportText(source.value)) : {
    valid: false,
    diagnostics: [{ message: "Firmware validator unavailable. Open the editor with all of its files in a WebAssembly-capable browser." }],
  };
  showValidation(result);
  return result;
}

byId("validate").addEventListener("click", checkPage);

byId("download").addEventListener("click", async () => {
  const result = await checkPage();
  if (!result.valid) {
    const firstError = result.diagnostics.find((diagnostic) => !diagnostic.warning);
    if (firstError?.line) showSourceLine(firstError.line);
    else byId("validate").focus();
    return;
  }
  if (!slot.reportValidity() || !actionName.reportValidity() || !keyTimes.reportValidity()) return;
  const invalidColor = [ledIdle, ledStep].find((input) => !input.checkValidity());
  if (invalidColor) {
    invalidColor.closest("details").open = true;
    invalidColor.reportValidity();
    return;
  }
  const invalid = globalControls.find((input) => !input.checkValidity());
  if (invalid) {
    const disclosure = invalid.closest("details");
    if (disclosure) disclosure.open = true;
    invalid.reportValidity();
    return;
  }
  const filename = fileName();
  const content = exportText(source.value);
  const url = URL.createObjectURL(new Blob([content], { type: "text/plain;charset=utf-8" }));
  const link = document.createElement("a");
  link.href = url;
  link.download = filename;
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1500);
  savedText = source.value;
  setStatus("Downloaded " + filename + ". Copy it to OPENCP/supersetup and eject the drive.");
});

window.addEventListener("beforeunload", (event) => {
  if (source.value === savedText) return;
  event.preventDefault();
  event.returnValue = true;
});

loadText(defaultPage, 0);
