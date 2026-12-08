import { captainModels } from "./lib/models.ts";
import { captainValidator, validatorUnavailableMessage } from "./lib/validator.ts";
import { captainPageText } from "./lib/page-text.ts";
import { makeZipArchive } from "./lib/zip.ts";
import { driveCapacity } from "./lib/setup-files.ts";
import { hexBytes, describeMidi } from "./lib/midi-messages.ts";
import { setting } from "./lib/page-model.ts";
import { openSessionStore } from "./lib/session-store.ts";
import { mount } from "svelte";
import { EditHistory } from "./preset/edit-history.svelte.ts";
import { EditorState, exportText, fileName, pageDraft } from "./preset/editor-state.svelte.ts";
import { SetupState } from "./preset/setup-state.svelte.ts";
import ModelSelect from "./components/ModelSelect.svelte";
import PageManager from "./preset/PageManager.svelte";
import ApplyDialog from "./preset/ApplyDialog.svelte";
import LearnDialog from "./preset/LearnDialog.svelte";
import NavigationPanel from "./preset/NavigationPanel.svelte";
import PageSettings from "./preset/PageSettings.svelte";
import SetupDialog from "./preset/SetupDialog.svelte";
import SwitchInspector from "./preset/SwitchInspector.svelte";
import SwitchPicker from "./preset/SwitchPicker.svelte";
import ValidationPanel from "./preset/ValidationPanel.svelte";
import { eventGestures, linkReport } from "./preset/page-links.ts";

export async function mountPresetEditor(root, monitorUrl) {
  const byId = (id) => root.querySelector("#" + id);
  const source = byId("source");
  const keyNames = captainModels.keyOrder;
  const defaultPage = "[GlobalSetup]\npage_name = [MIDI]\n";
  const pageLimit = 100;
  const maxLineBytes = 2047;
  // Only the 10s has a persistent drive; the other models run the 64 KiB RAM trial.
  const modelCapacity = () => state.model.id === "10s" ? driveCapacity : 64 * 1024;
  const state = new EditorState();
  const pages = state.pages;
  const history = new EditHistory();
  // Drafts saved before sessions moved to IndexedDB. Imported once, then removed.
  const legacyDraftKey = "open-captain.editor-drafts.v1";
  let sessionStore, savedSetup, saving, draftTimer;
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
    state.status = { text: message, error };
  }

  function switchSection() {
    return "key" + state.selectedKey.toLowerCase();
  }

  function actionSetting() {
    return state.actionSetting;
  }

  const setupHost = {
    makePage, selectPage, startPage: (slot, placeholder) => startPage(slot, placeholder), downloadFile,
    pagesChanged: scheduleSave, resetHistory: () => history.clear(),
  };
  const setupState = new SetupState(state, setupHost);
  const dialogAnchor = root.firstChild;
  const setupDialog = mount(SetupDialog, { target: root, anchor: dialogAnchor, props: { editor: state, setup: setupState, host: setupHost } });
  const applyDialog = mount(ApplyDialog, { target: root, anchor: dialogAnchor, props: { editor: state, host: setupHost } });
  const learnDialog = mount(LearnDialog, { target: root, anchor: dialogAnchor, props: { editor: state, onapply: applyLearned } });
  mount(PageManager, {
    target: byId("page-manager"),
    props: {
      editor: state, history, oncreate: createPage, onopen: openFiles, ondownload: downloadPage,
      onopensetup: () => setupDialog.show(), onapply: () => applyDialog.show(),
      canApply: typeof window.showDirectoryPicker === "function" && typeof window.showSaveFilePicker === "function",
      ondownloadall: downloadAll, onrestore: restoreEdit, onclose: closePage,
      onselect: (slot) => {
        selectPage(slot);
        setStatus("");
      },
    },
  });
  const switchPicker = mount(SwitchPicker, {
    target: byId("switch-picker"), props: { editor: state, monitorUrl, onselect: selectSwitch },
  });
  mount(ModelSelect, { target: byId("model-select"), props: { id: "preset-model" } });
  mount(PageSettings, {
    target: byId("page-settings"),
    props: { editor: state, onset: (name, value, list) => setProperty("globalsetup", name, value, list), onmove: moveSlot },
  });
  mount(SwitchInspector, {
    target: byId("switch-inspector"),
    props: {
      editor: state, onset: (name, value, list) => setProperty(switchSection(), name, value, list),
      onlearn: () => learnDialog.show(),
    },
  });

  function applyLearned(commands, replace) {
    const section = switchSection();
    const setting = actionSetting();
    const page = readPage(propertyText(source.value, section, setting, commands, true));
    const line = page.properties.get(section + "/" + setting).at(-1).index;
    if (new TextEncoder().encode(page.lines[line]).length > maxLineBytes) {
      return "This command list exceeds the firmware’s 2,047-byte line limit. Remove some captured messages or use a shorter list.";
    }
    setProperty(section, setting, commands, true);
    setStatus((replace ? "Replaced commands" : "Appended MIDI messages") + " for switch " + state.selectedLabel + ".");
    return null;
  }
  mount(ValidationPanel, { target: byId("validation-panel"), props: { editor: state, oncheck: checkPage, onjump: showSourceLine } });
  mount(NavigationPanel, { target: byId("navigation-panel"), props: { editor: state, oncheck: checkNavigation, onopen: showGesture } });

  function selectSwitch(key) {
    state.selectSwitch(key);
    scheduleSave();
  }

  function renderModel(next) {
    state.model = next;
    if (!next.keys.includes(state.selectedKey)) state.selectedKey = "1";
    clearValidation();
    clearNavigation();
  }

  function moveSlot(target) {
    if (pages.has(target)) {
      setStatus(fileName(target) + " is already open. Choose a free slot.", true);
      return false;
    }
    rememberEdit();
    pages.set(target, pages.get(state.activeSlot));
    pages.get(target).placeholder = false;
    pages.delete(state.activeSlot);
    state.activeSlot = target;
    clearNavigation();
    scheduleSave();
    setStatus("Moved to " + fileName(target) + ". Review page links to this slot.");
    return true;
  }

  source.addEventListener("input", () => {
    state.text = source.value;
    saveDraft(true);
  });
  source.addEventListener("blur", () => history.endTyping());

  const isDirty = (number) => state.isDirty(number);

  function saveDraft(typing = false) {
    const page = pages.get(state.activeSlot);
    if (page.text === state.text) return;
    rememberEdit(typing);
    page.text = state.text;
    page.title = pageTitle(page.text);
    page.placeholder = false;
    clearNavigation();
    clearValidation();
    scheduleSave();
    setStatus("");
  }

  function pageNumbers() {
    return [...pages.keys()].sort((a, b) => a - b);
  }

  const pageLabel = (number) => state.pageLabel(number);

  function pageTitle(text) {
    return setting(readModel(text), "page_name");
  }

  function makePage(text, savedSlot, placeholder = false) {
    return pageDraft({ text, title: pageTitle(text), baseline: { text, slot: savedSlot }, placeholder });
  }

  function snapshot() {
    return { activeSlot: state.activeSlot, selectedKey: state.selectedKey, gesture: state.gesture, step: state.currentStep,
      pages: [...pages].map(([slot, page]) => [slot, { ...page }]) };
  }

  function rememberEdit(typing = false) {
    history.record(snapshot(), typing);
  }

  function restoreEdit(redo) {
    if (state.busy) return;
    const revision = history.step(snapshot(), redo);
    if (!revision) return;
    pages.clear();
    for (const [number, page] of revision.pages) pages.set(number, pageDraft(page));
    clearNavigation();
    selectPage(revision.activeSlot);
    if (state.model.keys.includes(revision.selectedKey)) state.selectedKey = revision.selectedKey;
    state.gesture = revision.gesture;
    state.step = revision.step || 1;
    setStatus(redo ? "Redid editor change." : "Undid editor change.");
  }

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
    state.draftStatus = message;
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

  function selectPage(pageNumber) {
    history.endTyping();
    state.activeSlot = pageNumber;
    clearValidation();
    setText(pages.get(pageNumber).text);
    state.selectedKey = "1";
    state.gesture = "short_dw";
    state.step = 1;
    scheduleSave();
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

  function closePage() {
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
  }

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
      state.gesture = "short_up";
    }
    const description = starter ? " from the " + state.model.name + " starter preset" : "";
    setStatus("Created " + fileName(number) + description + ".");
  }
  async function openFiles(files) {
    if (state.busy) return;
    state.busy = true;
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
      state.busy = false;
    }
  }

  function clearValidation() {
    state.validation = null;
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

  function showValidation(result) {
    clearValidation();
    state.validation = result;
    if (!result.valid && result.diagnostics.some((diagnostic) => diagnostic.line && !diagnostic.warning)) {
      source.setAttribute("aria-invalid", "true");
      source.setAttribute("aria-describedby", "validation-summary");
    }
  }

  function validatorUnavailable() {
    return { valid: false, diagnostics: [{ message: validatorUnavailableMessage }] };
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

  function clearNavigation() {
    state.navigation = null;
  }

  function showGesture(number, link) {
    selectPage(number);
    state.selectedKey = keyNames[link.key];
    state.gesture = eventGestures[link.event];
    state.step = link.step;
    switchPicker.focusSelected();
  }

  function showNavigation(results) {
    state.navigation = linkReport(results, state.model, pageLabel);
    return state.navigation.warnings;
  }

  async function checkOpenPages() {
    const validate = await captainValidator;
    if (!validate) {
      const result = validatorUnavailable();
      showValidation(result);
      state.navigation = { summary: result.diagnostics[0].message, rows: [], more: 0, warnings: 0 };
      return null;
    }
    const numbers = pageNumbers();
    const results = new Map(numbers.map((number) => [number,
      validateForModel(validate, pages.get(number).text, number, numbers)]));
    return { results, linkWarnings: showNavigation(results) };
  }

  async function checkNavigation() {
    const check = await checkOpenPages();
    if (!check) return;
    const invalid = [...check.results.keys()].filter((number) => !check.results.get(number).valid);
    showValidation(check.results.get(state.activeSlot));
    if (invalid.length) {
      state.navigation = { ...state.navigation,
        summary: state.navigation.summary + " Check " + invalid.map(fileName).join(", ") + "." };
    }
  }

  function focusValidationError(result) {
    const firstError = result.diagnostics.find((diagnostic) => !diagnostic.warning);
    if (firstError?.line) showSourceLine(firstError.line);
    else byId("validate").focus();
  }

  function checkEditorFields() {
    const fields = ["page-slot", "action-name", "key-times", "led-idle", "led-step"].map(byId);
    const invalid = [...fields, ...root.querySelectorAll("[data-setting]")].find((input) => !input.validity.valid);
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

  async function downloadPage() {
    const result = await checkPage();
    if (!result.valid) {
      focusValidationError(result);
      return;
    }
    if (!checkEditorFields()) return;
    const filename = fileName(state.activeSlot);
    downloadFile(filename, new Blob([exportText(state.text)], { type: "text/plain;charset=utf-8" }));
    state.markSaved(state.activeSlot);
    scheduleSave();
    setStatus("Downloaded " + filename + ". Copy it to OPENCP/supersetup and eject the drive.");
  }

  async function downloadAll() {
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
    for (const number of pages.keys()) state.markSaved(number);
    scheduleSave();
    const warnings = [
      check.linkWarnings ? "Review the page navigation warnings." : "",
      [...check.results.values()].some((result) => result.diagnostics.some((diagnostic) => diagnostic.modelWarning)) ?
        "Some pages use switches unavailable on " + state.model.name + "." : "",
      size > modelCapacity() ? "The pages exceed the " + modelCapacity() / 1024 + " KiB " + state.model.name +
        " setup drive. Copy a subset." : "",
    ].filter(Boolean);
    setStatus(["Downloaded " + entries.length + (entries.length === 1 ? " page." : " pages."),
      "Extract the ZIP and copy the page files to OPENCP/supersetup.", ...warnings].join(" "), Boolean(warnings.length));
  }

  window.addEventListener("beforeunload", (event) => {
    void saveWorkspace();
    if (autosave && changes === savedChanges) return;
    if (![...pages].some(([number, page]) => isDirty(number, page))) return;
    event.preventDefault();
    event.returnValue = true;
  });

  captainModels.subscribe(renderModel);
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
    scheduleSave();
  });
  window.addEventListener("pagehide", saveWorkspace);
  document.addEventListener("visibilitychange", () => {
    if (document.visibilityState === "hidden") void saveWorkspace();
  });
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
