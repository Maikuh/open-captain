import { captainModels } from "./lib/models.ts";
import { captainValidator } from "./lib/validator.ts";
import { captainPageText } from "./lib/page-text.ts";
import { makeZipArchive } from "./lib/zip.ts";
import { hexBytes, describeMidi } from "./lib/midi-messages.ts";
import {
  colorText, commandText, eventCommands, eventName, isOn, isRingColor, keyModel, setting, uniformRingColor,
} from "./lib/page-model.ts";
import { openSessionStore } from "./lib/session-store.ts";
import { mount } from "svelte";
import { EditorState } from "./preset/editor-state.svelte.ts";
import DisplayPreview from "./preset/DisplayPreview.svelte";
import SwitchPicker from "./preset/SwitchPicker.svelte";
import { mountMidiLearn } from "./midi-learn.js";
import { mountSetup } from "./setup.js";

export async function mountPresetEditor(root, monitorUrl) {
  const byId = (id) => root.querySelector("#" + id);
  const source = byId("source");
  const slot = byId("page-slot");
  const status = byId("status");
  const draftStatus = byId("draft-status");
  const undoButton = byId("undo-edit");
  const redoButton = byId("redo-edit");
  const fileInput = byId("page-file");
  const pagePicker = byId("page-picker");
  const fileControls = [byId("new-page"), byId("new-starter"), byId("open-page"), byId("open-setup"), byId("download"), byId("download-all"),
    byId("close-page"), byId("learn-midi"), pagePicker, slot];
  const gesture = byId("gesture");
  const cycleStep = byId("cycle-step");
  const keyTimes = byId("key-times");
  const ledMode = byId("led-mode");
  const feedbackKind = byId("feedback-kind");
  const feedbackFields = ["channel", "number", "off", "on"].map((field) => byId("feedback-" + field));
  const feedbackSteps = byId("feedback-steps");
  const ledIdle = byId("led-idle");
  const ledStep = byId("led-step");
  const ledFields = [
    { input: ledIdle, select: byId("led-idle-preset"), swatch: byId("led-idle-swatch") },
    { input: ledStep, select: byId("led-step-preset"), swatch: byId("led-step-swatch") },
  ];
  const ledPresets = new Map([
    ["000000", "Off"], ["FFFFFF", "White"], ["FF3030", "Red"], ["FF6600", "Orange"],
    ["FFA000", "Amber"], ["FFE033", "Yellow"], ["38DD72", "Green"], ["36E4FF", "Cyan"],
    ["287BFF", "Blue"], ["A76DFF", "Purple"], ["FF5DAD", "Pink"],
  ]);
  const actionName = byId("action-name");
  const commands = byId("commands");
  const pageLoadCc = byId("page-load-cc");
  const globalControls = [...root.querySelectorAll("[data-setting]")];
  const globalCommands = [...root.querySelectorAll("[data-command-setting]")];
  const modelControls = [...root.querySelectorAll("[data-model-control]")];
  const keyNames = captainModels.keyOrder;
  const defaultPage = "[GlobalSetup]\npage_name = [MIDI]\n";
  const validationSummary = byId("validation-summary");
  const diagnosticsList = byId("diagnostics");
  const navigationSummary = byId("navigation-summary");
  const navigationResults = byId("navigation-results");
  const pageLimit = 100;
  const driveCapacity = 512 * 1024;
  // Only the 10s has a persistent drive; the other models run the 64 KiB RAM trial.
  const modelCapacity = () => state.model.id === "10s" ? driveCapacity : 64 * 1024;
  const pages = new Map();
  const state = new EditorState();
  let openingFiles = false;
  const undoEdits = [], redoEdits = [];
  // Drafts saved before sessions moved to IndexedDB. Imported once, then removed.
  const legacyDraftKey = "open-captain.editor-drafts.v1";
  let sessionStore, setupState, savedSetup, saving, draftTimer, typingAt;
  let autosave = false, saveAgain = false, legacyDrafts = false, changes = 0, savedChanges = 0;

  // One keystroke renders the same text several times, so reuse the last parse.
  let parsedText, parsedPage;
  function readPage(text) {
    if (text !== parsedText) {
      parsedPage = captainPageText.parse(text);
      parsedText = text;
    }
    return { ...parsedPage, lines: [...parsedPage.lines] };
  }

  const readModel = (text) => state.read(text);

  function syncColorPreset({ input, select, swatch }) {
    const color = uniformRingColor(input.value.trim());
    select.value = ledPresets.has(color) ? color : "";
    swatch.style.backgroundColor = color ? "#" + color : "";
  }

  function propertyText(text, section, name, value, list) {
    const page = readPage(text);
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
    return page.lines.join("\n");
  }

  function setProperty(section, name, value, list = false) {
    setText(propertyText(state.text, section, name, value, list));
    saveDraft();
  }

  function setText(text) {
    source.value = text;
    state.text = text;
  }

  function setStatus(message, error = false) {
    status.textContent = message;
    status.toggleAttribute("data-error", error);
  }

  function fileName(number) {
    return "page" + number + ".txt";
  }

  function switchSection() {
    return "key" + state.selectedKey.toLowerCase();
  }

  function actionSetting() {
    return state.actionSetting;
  }

  const switchPicker = mount(SwitchPicker, {
    target: byId("switch-picker"), props: { editor: state, monitorUrl, onselect: selectSwitch },
  });
  mount(DisplayPreview, { target: byId("display-preview"), props: { editor: state } });

  function selectSwitch(key) {
    state.selectedKey = key;
    renderSwitch(state.page, 1);
    scheduleSave();
  }

  function renderModel(next) {
    state.model = next;
    if (!next.keys.includes(state.selectedKey)) state.selectedKey = "1";
    for (const control of modelControls) {
      control.hidden = control.dataset.modelControl === "tft" ? next.segmented : next.id !== "10s";
    }
    clearValidation();
    clearNavigation();
    if (pages.size) renderPage();
  }

  function renderSwitch(page, step = Number(cycleStep.value) || 1) {
    const { steps: count, ledMode: mode, feedback } = keyModel(page, state.selectedKey);
    keyTimes.value = count;
    ledMode.value = mode;
    feedbackKind.value = feedback?.kind ?? "off";
    const numbers = !feedback ? [] : feedback.kind === "cc" ? [feedback.channel, feedback.number, feedback.off, feedback.on] :
      feedback.kind === "pcsteps" ? [feedback.channel] : [feedback.channel, feedback.number];
    feedbackFields.forEach((field, index) => {
      field.value = numbers[index] ?? [1, 0, 0, 127][index];
      field.setCustomValidity("");
    });
    feedbackSteps.value = feedback?.kind.endsWith("steps") ? feedback.steps.join(", ") : "";
    feedbackSteps.setCustomValidity("");
    updateFeedbackFields();
    const steps = Array.from({ length: count }, (_, index) => new Option(String(index + 1), index + 1));
    cycleStep.replaceChildren(...steps);
    cycleStep.value = Math.min(step, count);
    state.gesture = gesture.value;
    state.step = Number(cycleStep.value);
    const name = actionSetting();
    actionName.value = eventName(page, state.selectedKey, name);
    commands.value = eventCommands(page, state.selectedKey, name);
    ledIdle.value = colorText(page, state.selectedKey, 0);
    ledStep.value = colorText(page, state.selectedKey, Number(cycleStep.value));
    ledIdle.setCustomValidity("");
    ledStep.setCustomValidity("");
    for (const field of ledFields) syncColorPreset(field);
  }

  function renderPage() {
    const page = state.page;
    for (const input of globalControls) {
      const value = setting(page, input.dataset.setting, input.dataset.default);
      if (input.type === "checkbox") input.checked = isOn(value);
      else if (input.type === "number") input.value = Number(value);
      else input.value = value;
    }
    for (const input of globalCommands) input.value = commandText(page.expression.get(input.dataset.commandSetting));
    const loadCc = setting(page, "page_load_cc", "[off]");
    pageLoadCc.value = loadCc === "[off]" ? "" : loadCc;
    renderSwitch(page);
  }
  for (const input of globalCommands) {
    input.addEventListener("change", () => setProperty("globalsetup", input.dataset.commandSetting, input.value.trim(), true));
  }

  for (const input of globalControls) {
    input.addEventListener("change", () => {
      if (!input.reportValidity()) return;
      const value = input.type === "checkbox" ? (input.checked ? "on" : "off") : input.value.trim();
      setProperty("globalsetup", input.dataset.setting, "[" + value + "]");
    });
  }

  pageLoadCc.addEventListener("change", () => {
    setProperty("globalsetup", "page_load_cc", pageLoadCc.value.trim() || "[off]");
  });

  gesture.addEventListener("change", () => renderSwitch(state.page));
  cycleStep.addEventListener("change", () => renderSwitch(state.page));
  slot.addEventListener("change", () => {
    const target = Number(slot.value);
    if (!slot.reportValidity() || target === state.activeSlot) return;
    if (pages.has(target)) {
      slot.value = state.activeSlot;
      setStatus(fileName(target) + " is already open. Choose a free slot.", true);
      return;
    }
    rememberEdit();
    pages.set(target, pages.get(state.activeSlot));
    pages.get(target).placeholder = false;
    pages.delete(state.activeSlot);
    state.activeSlot = target;
    clearNavigation();
    renderPagePicker();
    setStatus("Moved to " + fileName(target) + ". Review page links to this slot.");
  });
  ledMode.addEventListener("change", () => setProperty(switchSection(), "ledmode", "[" + ledMode.value + "]"));
  function updateFeedbackFields() {
    const kind = feedbackKind.value;
    const steps = kind.endsWith("steps");
    byId("feedback-number-label").textContent = kind === "pc" ? "Program number" : "CC number";
    feedbackFields.forEach((field, index) => {
      field.disabled = kind === "off" || (index === 1 && kind === "pcsteps") || (index >= 2 && kind !== "cc");
      field.closest("label").hidden = field.disabled;
    });
    feedbackSteps.disabled = !steps;
    byId("feedback-steps-label").hidden = !steps;
    byId("feedback-steps-help").hidden = !steps;
  }
  feedbackSteps.addEventListener("input", () => feedbackSteps.setCustomValidity(""));
  byId("switch-feedback").addEventListener("change", (event) => {
    updateFeedbackFields();
    const enabled = feedbackFields.filter((field) => !field.disabled);
    const [, , off, on] = feedbackFields;
    on.setCustomValidity(!on.disabled && off.valueAsNumber === on.valueAsNumber ?
      "Use different on and off values." : "");
    if (enabled.some((field) => !field.reportValidity())) return;
    const setting = [feedbackKind.value.toUpperCase(), ...enabled.map((field) => field.valueAsNumber)];
    if (!feedbackSteps.disabled) {
      const values = feedbackSteps.value.split(",").map((value) => value.trim());
      const mapped = values.filter((value) => value !== "-").map(Number);
      const valid = values.length <= Number(keyTimes.value) && mapped.length > 0 &&
        values.every((value) => value === "-" || /^(?:\d+|0x[0-9a-f]+)$/i.test(value) && Number(value) <= 127) &&
        new Set(mapped).size === mapped.length;
      if (!valid) {
        if (event.target === feedbackKind && !feedbackSteps.value) { feedbackSteps.focus(); return; }
        feedbackSteps.setCustomValidity("Enter a unique value from 0 to 127 or a dash for each mapped step.");
        feedbackSteps.reportValidity();
        return;
      }
      feedbackSteps.setCustomValidity("");
      setting.push(...values.map((value) => value === "-" ? value : Number(value)));
    }
    setProperty(switchSection(), "feedback", setting.map((value) => "[" + value + "]").join(""));
  });
  keyTimes.addEventListener("change", () => {
    if (!keyTimes.reportValidity()) return;
    setProperty(switchSection(), "keytimes", "[" + keyTimes.value + "]");
    renderSwitch(state.page);
  });
  actionName.addEventListener("change", () => {
    if (!actionName.reportValidity()) return;
    const label = actionName.value.trim();
    setProperty(switchSection(), actionSetting() + "_name", label ? "[" + label + "]" : "[]");
  });

  for (const field of ledFields) {
    const { input, select } = field;
    for (const [hex, label] of ledPresets) select.add(new Option(label, hex));
    const commitColor = () => {
      const colors = input.value.trim();
      const valid = !colors || isRingColor(colors);
      input.setCustomValidity(valid ? "" : "Use one to three bracketed RGB values, such as [0x287BFF].");
      if (!input.reportValidity()) return;
      const index = input === ledIdle ? "0" : cycleStep.value;
      if (!colors) input.value = "[0x000000]";
      setProperty(switchSection(), "ledcolor" + index, input.value.trim());
      syncColorPreset(field);
    };
    input.addEventListener("change", commitColor);
    input.addEventListener("input", () => syncColorPreset(field));
    select.addEventListener("change", () => {
      if (!select.value) {
        input.focus();
        input.select();
        return;
      }
      input.value = "[0x" + select.value + "]";
      commitColor();
    });
  }

  function commitCommands() {
    const text = commands.value.replace(/\s*\n\s*/g, " ").trim();
    commands.value = text;
    setProperty(switchSection(), actionSetting(), text, true);
  }
  commands.addEventListener("change", commitCommands);
  for (const button of root.querySelectorAll("[data-command]")) {
    button.addEventListener("click", () => {
      commands.value = [commands.value.trim(), button.dataset.command].filter(Boolean).join(" ");
      commitCommands();
      commands.focus();
    });
  }

  source.addEventListener("input", () => {
    state.text = source.value;
    saveDraft(true);
    renderPage();
  });
  source.addEventListener("blur", () => { typingAt = undefined; });

  function isDirty(number, page) {
    return page.text !== page.baseline.text || number !== page.baseline.slot;
  }

  function saveDraft(typing = false) {
    const page = pages.get(state.activeSlot);
    if (page.text === state.text) return;
    rememberEdit(typing);
    page.text = state.text;
    page.title = pageTitle(page.text);
    page.placeholder = false;
    clearNavigation();
    clearValidation();
    renderPagePicker();
    setStatus("");
  }

  function pageNumbers() {
    return [...pages.keys()].sort((a, b) => a - b);
  }

  function pageLabel(number) {
    const { title } = pages.get(number);
    return fileName(number) + (title ? " · " + title : "");
  }

  function pageTitle(text) {
    return setting(readModel(text), "page_name");
  }

  function makePage(text, savedSlot, placeholder = false) {
    return { text, title: pageTitle(text), baseline: { text, slot: savedSlot }, placeholder };
  }

  function updateUndoButtons() {
    undoButton.disabled = openingFiles || !undoEdits.length;
    redoButton.disabled = openingFiles || !redoEdits.length;
  }

  function snapshot() {
    return { activeSlot: state.activeSlot, selectedKey: state.selectedKey, gesture: gesture.value, step: Number(cycleStep.value),
      pages: [...pages].map(([slot, page]) => [slot, { ...page }]) };
  }

  function rememberEdit(typing = false) {
    const now = performance.now();
    if (!typing || typingAt === undefined || now - typingAt > 750) {
      undoEdits.push(snapshot());
      if (undoEdits.length > 50) undoEdits.shift();
    }
    typingAt = typing ? now : undefined;
    redoEdits.length = 0;
    updateUndoButtons();
  }

  function resetHistory() {
    undoEdits.length = redoEdits.length = 0;
    typingAt = undefined;
    updateUndoButtons();
  }

  function restoreEdit(redo) {
    if (openingFiles) return;
    const from = redo ? redoEdits : undoEdits;
    const to = redo ? undoEdits : redoEdits;
    const revision = from.pop();
    if (!revision) return;
    to.push(snapshot());
    pages.clear();
    for (const [number, page] of revision.pages) pages.set(number, page);
    clearNavigation();
    selectPage(revision.activeSlot);
    if (state.model.keys.includes(revision.selectedKey)) state.selectedKey = revision.selectedKey;
    gesture.value = revision.gesture;
    renderSwitch(state.page, revision.step || 1);
    updateUndoButtons();
    const previousButton = redo ? redoButton : undoButton;
    if (document.activeElement === previousButton && previousButton.disabled) (redo ? undoButton : redoButton).focus();
    setStatus(redo ? "Redid editor change." : "Undid editor change.");
  }

  undoButton.addEventListener("click", () => restoreEdit(false));
  redoButton.addEventListener("click", () => restoreEdit(true));
  root.addEventListener("keydown", (event) => {
    if (event.isComposing || event.altKey || !(event.ctrlKey || event.metaKey) || root.querySelector("dialog[open]")) return;
    const key = event.key.toLowerCase();
    if (key !== "z" && (key !== "y" || !event.ctrlKey)) return;
    if (event.target !== source && event.target.matches("input, textarea, [contenteditable]")) return;
    event.preventDefault();
    restoreEdit(key === "y" || event.shiftKey);
  });
  source.addEventListener("beforeinput", (event) => {
    if (event.inputType !== "historyUndo" && event.inputType !== "historyRedo") return;
    event.preventDefault();
    restoreEdit(event.inputType === "historyRedo");
  });

  function showDraftStatus(message) {
    if (draftStatus.textContent !== message) draftStatus.textContent = message;
    draftStatus.hidden = !message;
  }

  function restorePages(saved) {
    if (!Array.isArray(saved?.pages) || !saved.pages.length || saved.pages.length > pageLimit) return null;
    const isSlot = (slot) => Number.isInteger(slot) && slot >= 0 && slot < pageLimit;
    const restored = new Map();
    for (const [slot, entry] of saved.pages) {
      if (!isSlot(slot) || restored.has(slot) || typeof entry?.text !== "string" ||
          typeof entry.baseline?.text !== "string" || (entry.baseline.slot !== null && !isSlot(entry.baseline.slot)) ||
          (entry.setupSlot !== undefined && !isSlot(entry.setupSlot))) return null;
      const page = makePage(entry.text, entry.baseline.slot, entry.placeholder === true);
      page.baseline.text = entry.baseline.text;
      if (entry.setupSlot !== undefined) page.setupSlot = entry.setupSlot;
      restored.set(slot, page);
    }
    if (!restored.has(saved.activeSlot)) return null;
    for (const [slot, page] of restored) pages.set(slot, page);
    return saved.activeSlot;
  }

  function readLegacyDrafts() {
    try {
      const stored = window.localStorage.getItem(legacyDraftKey);
      return stored === null ? null : JSON.parse(stored);
    } catch {
      return null;
    }
  }

  const onlyPlaceholder = () => pages.size === 1 && pages.get(0)?.placeholder;

  function sessionSnapshot() {
    if (onlyPlaceholder()) return null;
    return { activeSlot: state.activeSlot, selectedKey: state.selectedKey, pages: [...pages].map(([slot, { text, baseline, placeholder, setupSlot }]) =>
      [slot, { text, baseline: { ...baseline }, placeholder, ...(setupSlot === undefined ? {} : { setupSlot }) }]) };
  }

  function scheduleSave() {
    if (!autosave) return;
    changes += 1;
    clearTimeout(draftTimer);
    draftTimer = setTimeout(saveWorkspace, 250);
  }

  async function saveWorkspace() {
    clearTimeout(draftTimer);
    draftTimer = undefined;
    if (!autosave || changes === savedChanges) return;
    if (saving) {
      saveAgain = true;
      return;
    }
    const pending = changes;
    const setup = setupState.current();
    saving = sessionStore.save({ session: sessionSnapshot(), setup: setup === savedSetup ? undefined : setup });
    try {
      if (await saving === "conflict") {
        autosave = false;
        showDraftStatus("Drafts changed in another tab. Download your pages to keep this version.");
        return;
      }
      savedChanges = pending;
      savedSetup = setup;
      if (legacyDrafts) {
        legacyDrafts = false;
        try { window.localStorage.removeItem(legacyDraftKey); } catch {}
      }
      showDraftStatus(onlyPlaceholder() ? "" : "Drafts saved in this browser.");
    } catch {
      showDraftStatus("Browser storage is unavailable or full. Download your pages to keep them.");
    } finally {
      saving = undefined;
      if (saveAgain) {
        saveAgain = false;
        void saveWorkspace();
      }
    }
  }

  function renderPagePicker() {
    pagePicker.replaceChildren(...pageNumbers().map((number) => {
      const edited = isDirty(number, pages.get(number));
      return new Option(pageLabel(number) + (edited ? " (unsaved)" : ""), number);
    }));
    pagePicker.value = state.activeSlot;
    scheduleSave();
  }

  function selectPage(pageNumber) {
    typingAt = undefined;
    state.activeSlot = pageNumber;
    clearValidation();
    setText(pages.get(pageNumber).text);
    slot.value = pageNumber;
    state.selectedKey = "1";
    gesture.value = "short_dw";
    cycleStep.value = "";
    renderPagePicker();
    renderPage();
  }

  function freeSlot() {
    for (let number = 0; number < pageLimit; number += 1) {
      if (!pages.has(number)) return number;
    }
    return null;
  }

  function startPage(number, placeholder = false, text = defaultPage) {
    pages.set(number, makePage(text, placeholder ? number : null, placeholder));
    selectPage(number);
  }

  pagePicker.addEventListener("change", () => {
    selectPage(Number(pagePicker.value));
    setStatus("");
  });

  byId("close-page").addEventListener("click", () => {
    const page = pages.get(state.activeSlot);
    if (isDirty(state.activeSlot, page) && !window.confirm("Discard changes to " + fileName(state.activeSlot) + "?")) return;
    rememberEdit();
    const closed = state.activeSlot;
    pages.delete(closed);
    clearNavigation();
    if (pages.size) {
      const next = pageNumbers().find((number) => number > closed) ?? pageNumbers().at(-1);
      selectPage(next);
    } else startPage(0, true);
    setStatus("Closed " + fileName(closed) + ".");
  });

  function createPage(starter = false) {
    const replacePlaceholder = pages.get(state.activeSlot).placeholder && !isDirty(state.activeSlot, pages.get(state.activeSlot));
    const number = replacePlaceholder ? state.activeSlot : freeSlot();
    if (number === null) {
      setStatus("All 100 page slots are open. Close a page to add another.", true);
      return;
    }
    rememberEdit();
    clearNavigation();
    startPage(number, false, starter ? captainModels.starter(state.model) : defaultPage);
    if (starter) {
      gesture.value = "short_up";
      renderSwitch(state.page, 1);
    }
    const description = starter ? " from the " + state.model.name + " starter preset" : "";
    setStatus("Created " + fileName(number) + description + ".");
  }
  byId("new-page").addEventListener("click", () => createPage());
  byId("new-starter").addEventListener("click", () => createPage(true));

  byId("open-page").addEventListener("click", () => fileInput.click());
  fileInput.addEventListener("change", async () => {
    const files = Array.from(fileInput.files);
    fileInput.value = "";
    if (!files.length || openingFiles) return;
    openingFiles = true;
    updateUndoButtons();
    for (const control of fileControls) control.disabled = true;
    try {
      const namedSlot = (file) => {
        const match = /^page(\d+)\.txt$/i.exec(file.name);
        return match ? Number(match[1]) : null;
      };
      // Allocate named slots before assigning filenames without a slot.
      const ordered = [...files.filter((file) => namedSlot(file) !== null),
        ...files.filter((file) => namedSlot(file) === null)];
      const skipped = [];
      const converted = [];
      const opened = [];
      const validFiles = [];
      for (const file of ordered) {
        const named = namedSlot(file);
        if (named !== null && named >= pageLimit) {
          skipped.push(file.name + " is outside slots 0–99.");
          continue;
        }
        if (file.size > driveCapacity) {
          skipped.push(file.name + " exceeds 512 KiB.");
          continue;
        }
        const bytes = await file.arrayBuffer();
        let text;
        try {
          text = new TextDecoder("utf-8", { fatal: true }).decode(bytes);
        } catch {
          // Older pages may use a legacy single-byte encoding; keep them editable.
          text = new TextDecoder("windows-1252").decode(bytes);
          converted.push(file.name);
        }
        text = text.replace(/\r\n?/g, "\n");
        validFiles.push({ name: file.name, named, text });
      }
      for (const { name, named, text } of validFiles) {
        const placeholder = pages.get(state.activeSlot);
        const replacePlaceholder = placeholder?.placeholder && !isDirty(state.activeSlot, placeholder);
        const number = named ?? (replacePlaceholder ? state.activeSlot : freeSlot());
        if (number === null || (pages.has(number) && !(replacePlaceholder && number === state.activeSlot))) {
          skipped.push(name + (number === null ? " has no free slot." : " conflicts with open " + fileName(number) + "."));
          continue;
        }
        if (!opened.length) rememberEdit();
        if (replacePlaceholder) pages.delete(state.activeSlot);
        pages.set(number, makePage(text, name === fileName(number) ? number : null));
        if (replacePlaceholder) selectPage(number);
        opened.push({ number, name });
      }
      if (opened.length) {
        clearNavigation();
        selectPage(opened[0].number);
      }
      const imported = opened.length === 1 ? "Opened " + opened[0].name + "." :
        opened.length ? "Opened " + opened.length + " pages." : "";
      const issues = skipped.length > 3 ? [...skipped.slice(0, 3), (skipped.length - 3) + " more skipped."] : skipped;
      const otherWarnings = opened.filter(({ number }) => number !== state.activeSlot &&
        captainModels.unavailableKeys(state.model, readModel(pages.get(number).text).sections).length).length;
      const warning = otherWarnings ? "Switch assignments need review in " + otherWarnings +
        (otherWarnings === 1 ? " other imported page." : " other imported pages.") : "";
      const encoding = converted.length ? "Converted " + converted.slice(0, 3).join(", ") +
        (converted.length > 3 ? " and " + (converted.length - 3) + " more" : "") +
        " from a non-UTF-8 encoding. Check names for wrong characters." : "";
      setStatus([imported, ...issues, warning, encoding].filter(Boolean).join(" "),
        Boolean(skipped.length || converted.length));
    } finally {
      openingFiles = false;
      updateUndoButtons();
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
    const lines = state.text.split("\n");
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

  function validatorUnavailable() {
    return { valid: false, diagnostics: [{
      message: "Firmware validator unavailable. Open the editor with all of its files in a WebAssembly-capable browser.",
    }] };
  }

  function validateForModel(validate, text, number, inventory) {
    const result = validate(exportText(text), number, inventory);
    const { sections } = readModel(text);
    for (const { key, line } of captainModels.unavailableKeys(state.model, sections)) {
      result.diagnostics.push({
        line, setting: "[key" + key + "]", message: "Switch is unavailable on " + state.model.name + ".",
        warning: true, modelWarning: true,
      });
    }
    return result;
  }

  async function checkPage() {
    const validate = await captainValidator;
    const result = validate ? validateForModel(validate, state.text) : validatorUnavailable();
    showValidation(result);
    return result;
  }

  byId("validate").addEventListener("click", checkPage);

  function clearNavigation() {
    navigationSummary.textContent = "";
    navigationResults.replaceChildren();
    navigationResults.hidden = true;
  }

  function showGesture(number, link) {
    selectPage(number);
    const key = keyNames[link.key];
    state.selectedKey = key;
    gesture.value = ["short_dw", "long", "short_up", "long_up"][link.event];
    renderSwitch(state.page, link.step);
    switchPicker.focusSelected();
  }

  function showNavigation(results) {
    clearNavigation();
    const broken = [];
    const resolved = [];
    let unavailable = 0;
    const invalid = [...results].filter(([, result]) => !result.valid).map(([number]) => number);
    const eventLabels = ["Press", "Hold", "Short release", "Long release"];
    for (const [number, { links = [] }] of results) {
      for (const link of links) {
        const { step, event, target, missing } = link;
        const key = keyNames[link.key];
        if (!state.model.keys.includes(key)) {
          unavailable += 1;
          continue;
        }
        const origin = fileName(number) + " · " + captainModels.label(state.model, key) + " · " + eventLabels[event] + " · Step " + step;
        const open = () => showGesture(number, link);
        if (target === null) {
          const message = missing === null ? "No other open page to navigate to." : fileName(missing) + " is missing.";
          broken.push({ origin, message, open, warning: true });
        } else if (invalid.includes(target)) {
          broken.push({ origin, message: fileName(target) + " has firmware errors.", open, warning: true });
        } else {
          const label = pageLabel(target);
          resolved.push({ origin, message: target === number ? "Stays on " + label : "→ " + label, open });
        }
      }
    }
    const count = resolved.length + broken.length;
    const summary = count ? count + (count === 1 ? " link checked." : " links checked.") : "No page links found.";
    const issues = broken.length ? " " + broken.length + (broken.length === 1 ? " needs attention." : " need attention.") : "";
    const skipped = invalid.length ? " Skipped pages with firmware errors." : "";
    const modelSkipped = unavailable ? " Skipped links on switches unavailable on " + state.model.name + "." : "";
    navigationSummary.textContent = summary + issues + skipped + modelSkipped;
    const items = [...broken, ...resolved].slice(0, 80);
    for (const { origin, message, open, warning } of items) {
      const row = document.createElement("li");
      const button = document.createElement("button");
      button.type = "button";
      button.textContent = origin;
      button.addEventListener("click", open);
      const detail = document.createElement("span");
      detail.toggleAttribute("data-warning", Boolean(warning));
      detail.textContent = message;
      row.append(button, detail);
      navigationResults.append(row);
    }
    if (count > items.length) {
      const more = document.createElement("li");
      more.textContent = (count - items.length) + " additional results.";
      navigationResults.append(more);
    }
    navigationResults.hidden = !count;
    return broken.length;
  }

  async function checkOpenPages() {
    const validate = await captainValidator;
    if (!validate) {
      const result = validatorUnavailable();
      showValidation(result);
      navigationSummary.textContent = result.diagnostics[0].message;
      return null;
    }
    const numbers = pageNumbers();
    const results = new Map(numbers.map((number) => [number,
      validateForModel(validate, pages.get(number).text, number, numbers)]));
    return { results, linkWarnings: showNavigation(results) };
  }

  byId("check-navigation").addEventListener("click", async () => {
    const check = await checkOpenPages();
    if (!check) return;
    const invalid = [...check.results.keys()].filter((number) => !check.results.get(number).valid);
    showValidation(check.results.get(state.activeSlot));
    if (invalid.length) {
      navigationSummary.textContent += " Check " + invalid.map(fileName).join(", ") + ".";
    }
  });

  function focusValidationError(result) {
    const firstError = result.diagnostics.find((diagnostic) => !diagnostic.warning);
    if (firstError?.line) showSourceLine(firstError.line);
    else byId("validate").focus();
  }

  function checkEditorFields() {
    const invalid = [slot, actionName, keyTimes, ledIdle, ledStep, ...globalControls]
      .find((input) => !input.closest("[data-model-control][hidden]") && !input.validity.valid);
    if (!invalid) return true;
    const disclosure = invalid.closest("details");
    if (disclosure) disclosure.open = true;
    invalid.reportValidity();
    return false;
  }

  function downloadFile(filename, blob) {
    const url = URL.createObjectURL(blob);
    const link = document.createElement("a");
    link.href = url;
    link.download = filename;
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1500);
  }

  const simulatorPanel = byId("simulator");
  const simulatorReset = byId("simulator-reset");
  const simulatorSession = byId("simulator-session");
  const simulatorStatus = byId("simulator-status");
  const simulatorSwitches = byId("simulator-switches");
  const simulatorLog = byId("simulator-midi");
  let simulator, simulatorFrame, simulatorAt;

  const simulatorFeedback = byId("simulator-feedback-bytes");
  simulatorFeedback.addEventListener("input", () => simulatorFeedback.setCustomValidity(""));
  byId("simulator-feedback").addEventListener("submit", (event) => {
    event.preventDefault();
    const message = simulatorFeedback.value.trim();
    if (!/^(?:b[\da-f]\s+[0-7][\da-f]\s+[0-7][\da-f]|c[\da-f]\s+[0-7][\da-f])$/i.test(message)) {
      simulatorFeedback.setCustomValidity("Enter one Control Change or Program Change in spaced hexadecimal bytes.");
      simulatorFeedback.reportValidity();
      return;
    }
    simulator?.receive(Uint8Array.from(message.split(/\s+/), (byte) => Number.parseInt(byte, 16)));
  });

  function advanceSimulator(at) {
    simulatorFrame = undefined;
    if (!simulatorPanel.open || !root.isConnected) return;
    const elapsed = Math.floor(at - simulatorAt);
    if (elapsed > 0) {
      simulatorAt += elapsed;
      simulator.advance(elapsed);
    }
    simulatorFrame = requestAnimationFrame(advanceSimulator);
  }

  function resumeSimulator() {
    if (!simulator || simulatorFrame !== undefined) return;
    simulatorAt = performance.now();
    simulatorFrame = requestAnimationFrame(advanceSimulator);
  }

  simulatorPanel.addEventListener("toggle", () => {
    if (simulatorPanel.open) resumeSimulator();
    else if (simulatorFrame !== undefined) {
      cancelAnimationFrame(simulatorFrame);
      simulatorFrame = undefined;
    }
  });

  simulatorReset.addEventListener("click", async () => {
    simulatorReset.disabled = true;
    try {
      const validate = await captainValidator;
      const preset = pages.get(state.activeSlot);
      if (!validate || !preset || !validate(preset.text).valid) {
        simulatorStatus.textContent = validate ? "Fix errors in the current preset before running it." :
          "The firmware simulator could not load.";
        return;
      }
      const previewModel = state.model;
      const drafts = new Map([...pages].filter(([number, page]) => number === state.activeSlot || !page.placeholder)
        .map(([number, page]) => [number, page.text]));
      simulatorLog.replaceChildren();
      simulatorSwitches.style.setProperty("--switch-columns", previewModel.rows[0].length);
      simulatorSwitches.toggleAttribute("data-vertical", previewModel.segmented);
      const switches = previewModel.keys.map((key) => {
        const index = keyNames.indexOf(key);
        const button = document.createElement("button");
        button.type = "button";
        button.className = "footswitch simulator-switch";
        button.textContent = captainModels.label(previewModel, key);
        const ring = document.createElement("span");
        ring.className = "simulator-ring";
        ring.setAttribute("aria-hidden", "true");
        const leds = Array.from({ length: 3 }, () => document.createElement("i"));
        ring.append(...leds);
        button.append(ring);
        button.addEventListener("click", () => {
          simulator.gesture(index, Number(byId("simulator-gesture").value));
          resumeSimulator();
        });
        return { index, button, leds };
      });
      simulatorSwitches.replaceChildren(...switches.map(({ button }) => button));
      const display = byId("simulator-display");
      display.toggleAttribute("data-segmented", previewModel.segmented);
      const appendMidi = (port, bytes) => {
        const event = document.createElement("li");
        event.textContent = (port === 0 ? "USB" : "DIN") + " · " + describeMidi(bytes) + " · " + hexBytes(bytes);
        simulatorLog.append(event);
        if (simulatorLog.children.length > 40) simulatorLog.firstElementChild.remove();
      };
      const render = ({ slot, name, program, action, midi, leds, held, bpm, menu, pageError, group, offset, theme }) => {
        display.dataset.theme = theme ? "amber" : "classic";
        let label = action;
        if (pageError) label = "Page unavailable";
        else if (menu) label = "Menu";
        else if (previewModel.segmented) {
          if (bpm) label = String(bpm);
          else if (program === null) label = "P" + String(slot).padStart(2, "0");
          else label = String(program).padStart(3, "0");
        } else if (program !== null) {
          label = group ? Math.floor(program / group) + offset + String.fromCharCode(65 + program % group) :
            String(program + offset).padStart(3, "0");
        }
        byId("simulator-page").textContent = previewModel.segmented ? "" : name;
        byId("simulator-action").textContent = label;
        byId("simulator-caption").textContent = previewModel.segmented ? "" :
          [program === null ? "" : action, midi, bpm ? bpm + " BPM" : ""].filter(Boolean).join(" · ");
        for (const { index, button, leds: dots } of switches) {
          const colors = dots.map((dot, i) => {
            const color = "#" + leds[index * 3 + i].toString(16).padStart(6, "0");
            dot.style.backgroundColor = color;
            return color;
          });
          button.setAttribute("aria-pressed", String(Boolean(held & (1 << index))));
          button.title = colors.every((color) => color === "#000000") ? "Ring off" : colors.join(" ");
        }
      };
      const mask = switches.reduce((value, { index }) => value | (1 << index), 0);
      simulator = validate.simulate(state.activeSlot, drafts, mask, previewModel.segmented ? 2 : previewModel.id === "10s" ? 0 : 1,
        appendMidi, render);
      simulatorSession.hidden = false;
      simulatorStatus.textContent = "Running " + previewModel.name + " from page " + state.activeSlot + ".";
      resumeSimulator();
    } finally {
      simulatorReset.disabled = false;
    }
  });

  function markSaved(number) {
    const page = pages.get(number);
    page.baseline.text = page.text;
    page.baseline.slot = number;
    page.placeholder = false;
  }

  byId("download").addEventListener("click", async () => {
    const result = await checkPage();
    if (!result.valid) {
      focusValidationError(result);
      return;
    }
    if (!checkEditorFields()) return;
    const filename = fileName(state.activeSlot);
    downloadFile(filename, new Blob([exportText(state.text)], { type: "text/plain;charset=utf-8" }));
    markSaved(state.activeSlot);
    renderPagePicker();
    setStatus("Downloaded " + filename + ". Copy it to OPENCP/supersetup and eject the drive.");
  });

  byId("download-all").addEventListener("click", async () => {
    const check = await checkOpenPages();
    if (!check) return;
    const invalid = [...check.results].find(([, result]) => !result.valid);
    if (invalid) {
      const [number, result] = invalid;
      selectPage(number);
      showValidation(result);
      setStatus("Fix firmware errors in " + fileName(number) + " before downloading.", true);
      focusValidationError(result);
      return;
    }
    if (!checkEditorFields()) return;
    showValidation(check.results.get(state.activeSlot));
    const encoder = new TextEncoder();
    const entries = pageNumbers().map((number) => ({
      name: "supersetup/" + fileName(number), bytes: encoder.encode(exportText(pages.get(number).text)),
    }));
    const size = entries.reduce((total, entry) => total + entry.bytes.length, 0);
    downloadFile("open-captain-pages.zip", makeZipArchive(entries));
    for (const number of pages.keys()) markSaved(number);
    renderPagePicker();
    const warnings = [
      check.linkWarnings ? "Review the page navigation warnings." : "",
      [...check.results.values()].some((result) => result.diagnostics.some((diagnostic) => diagnostic.modelWarning)) ?
        "Some pages use switches unavailable on " + state.model.name + "." : "",
      size > modelCapacity() ? "The pages exceed the " + modelCapacity() / 1024 + " KiB " + state.model.name +
        " setup drive. Copy a subset." : "",
    ].filter(Boolean);
    setStatus(["Downloaded " + entries.length + (entries.length === 1 ? " page." : " pages."),
      "Extract the ZIP and copy the page files to OPENCP/supersetup.", ...warnings].join(" "), Boolean(warnings.length));
  });

  window.addEventListener("beforeunload", (event) => {
    void saveWorkspace();
    if (autosave && changes === savedChanges) return;
    if (![...pages].some(([number, page]) => isDirty(number, page))) return;
    event.preventDefault();
    event.returnValue = true;
  });

  captainModels.bind(byId("preset-model"), renderModel);
  let stored = { session: null, setup: null };
  try {
    sessionStore = await openSessionStore();
    stored = await sessionStore.load();
    autosave = true;
  } catch {}
  const legacy = stored.session ? null : readLegacyDrafts();
  const saved = stored.session ?? legacy;
  const recovered = restorePages(saved);
  if (recovered === null) startPage(0, true);
  else {
    selectPage(recovered);
    if (state.model.keys.includes(saved.selectedKey)) selectSwitch(saved.selectedKey);
    setStatus("Restored drafts from this browser.");
  }
  captainValidator.then((validate) => {
    state.firmware = validate;
    for (const page of pages.values()) page.title = pageTitle(page.text);
    renderPagePicker();
    renderPage();
  });
  window.addEventListener("pagehide", saveWorkspace);
  document.addEventListener("visibilitychange", () => {
    if (document.visibilityState === "hidden") void saveWorkspace();
  });
  const editor = {
    byId, source, gesture, cycleStep, commands, pages, driveCapacity, readPage, propertyText,
    switchSection, actionSetting, commitCommands, setStatus, fileName, makePage, clearNavigation,
    isDirty, selectPage, startPage, pageNumbers, pageLabel, exportText, validatorUnavailable,
    downloadFile, markSaved, renderPagePicker, resetHistory,
    get activeSlot() { return state.activeSlot; },
    get selectedSwitchLabel() { return state.selectedLabel; },
  };
  mountMidiLearn(editor);
  setupState = mountSetup(editor);
  if (stored.setup) setupState.restore(stored.setup);
  savedSetup = setupState.current();
  savedChanges = changes;
  if (!autosave) showDraftStatus("Browser autosave is unavailable. Download your pages to keep them.");
  else if (legacy) {
    legacyDrafts = true;
    changes += 1;
    void saveWorkspace();
  }
}
