import { downloadFile } from "../lib/download.ts";
import { captainModels, type DeviceModel } from "../lib/models.ts";
import { setting, type Gesture } from "../lib/page-model.ts";
import { captainPageText } from "../lib/page-text.ts";
import type { EditorSession } from "../lib/session-store.ts";
import { driveCapacity, setupUsage, volumeDataBytes } from "../lib/setup-files.ts";
import { captainValidator, validatorUnavailableMessage, type PageLink, type ValidationResult, type Validator }
  from "../lib/validator.ts";
import { makeZipArchive } from "../lib/zip.ts";
import { Autosave } from "./autosave.ts";
import { EditHistory } from "./edit-history.svelte.ts";
import { EditorState, exportText, fileName, pageDraft, type PageDraft } from "./editor-state.svelte.ts";
import { eventGestures, linkReport } from "./page-links.ts";
import { SetupState, type SetupHost } from "./setup-state.svelte.ts";

/** What the commands need from the rendered page: focus, selection and field validity. */
export interface EditorView {
  focusSwitch(): void;
  showSourceLine(line: number): void;
  focusCheck(): void;
  /** Reports the first invalid field and returns false when there is one. */
  checkFields(): boolean;
}

interface Snapshot {
  activeSlot: number;
  selectedKey: string;
  gesture: Gesture;
  step: number;
  pages: [number, PageDraft][];
}

const defaultPage = "[GlobalSetup]\npage_name = [MIDI]\n";
const pageLimit = 100;
const maxLineBytes = 2047;
const keyNames = captainModels.keyOrder;

/** The preset editor's commands over `EditorState`: page files, edits, history, checks and autosave. */
export class PresetController {
  readonly state = new EditorState();
  readonly history = new EditHistory<Snapshot>();
  readonly setup: SetupState;
  readonly setupHost: SetupHost;
  #autosave: Autosave;
  #view: EditorView | undefined;

  constructor() {
    this.setupHost = {
      makePage: (text, slot) => this.#makePage(text, slot),
      selectPage: (slot) => this.selectPage(slot),
      startPage: (slot, placeholder) => this.#startPage(slot, placeholder),
      downloadFile,
      pagesChanged: () => this.#autosave.schedule(),
      resetHistory: () => this.history.clear(),
    };
    this.setup = new SetupState(this.state, this.setupHost);
    this.#autosave = new Autosave({
      session: () => this.#session(),
      setup: () => this.setup.current(),
      report: (message) => { this.state.draftStatus = message; },
      conflict: (active) => { this.state.draftConflict = active; },
    });
  }

  get #pages() {
    return this.state.pages;
  }

  #status(text: string, error = false) {
    this.state.status = { text, error };
  }

  /** Restores the stored session, or starts on a blank page. */
  async start(view: EditorView) {
    this.#view = view;
    const stored = await this.#autosave.load();
    const recovered = this.#restorePages(stored.session);
    if (recovered === null) this.#startPage(0, true);
    else {
      this.selectPage(recovered);
      const key = stored.session!.selectedKey;
      if (key && this.state.model.keys.includes(key)) this.selectSwitch(key);
      this.#status("Restored drafts from this browser.");
    }
    if (stored.setup) this.setup.restore(stored.setup);
    this.#autosave.start(stored.legacy);
    void captainValidator.then((validate) => {
      this.state.firmware = validate;
      for (const page of this.#pages.values()) page.title = this.#title(page.text);
    });
  }

  saveNow() {
    return this.#autosave.save();
  }

  keepThisVersion() {
    return this.#autosave.keepThisVersion();
  }

  /** True when leaving would lose edits that are neither downloaded nor autosaved. */
  get unsaved() {
    return !this.#autosave.saved && this.state.pageNumbers.some((slot) => this.state.isDirty(slot));
  }

  setModel(model: DeviceModel) {
    this.state.model = model;
    if (!model.keys.includes(this.state.selectedKey)) this.state.selectedKey = "1";
    this.state.validation = this.state.navigation = null;
  }

  // Edits

  /** Replaces the active page's text, as typing in the source does. */
  edit(text: string, typing = false) {
    this.state.text = text;
    const page = this.#pages.get(this.state.activeSlot)!;
    if (page.text === text) return;
    this.#remember(typing);
    page.text = text;
    page.title = this.#title(text);
    page.placeholder = false;
    this.state.validation = this.state.navigation = null;
    this.#autosave.schedule();
    this.#status("");
  }

  setProperty(section: string, name: string, value: string, list = false) {
    this.edit(captainPageText.withProperty(this.state.text, section, name, value, list));
  }

  get switchSection() {
    return "key" + this.state.selectedKey.toLowerCase();
  }

  setSwitchProperty(name: string, value: string, list = false) {
    this.setProperty(this.switchSection, name, value, list);
  }

  /** Writes learned commands to the selected gesture; returns an error when the line would be too long. */
  applyLearned(commands: string, replace: boolean) {
    const { switchSection: section } = this;
    const name = this.state.actionSetting;
    const line = captainPageText.propertyLine(captainPageText.withProperty(this.state.text, section, name, commands, true),
      section, name) ?? "";
    if (new TextEncoder().encode(line).length > maxLineBytes) {
      return "This command list exceeds the firmware’s 2,047-byte line limit. Remove some captured messages or use a shorter list.";
    }
    this.setProperty(section, name, commands, true);
    this.#status((replace ? "Replaced commands" : "Appended MIDI messages") + " for switch " + this.state.selectedLabel + ".");
    return null;
  }

  selectSwitch(key: string) {
    this.state.selectSwitch(key);
    this.#autosave.schedule();
  }

  /** Shows the switch pressed on a connected pedal, on its page when that page is open. */
  followPedal(key: string, slot: number) {
    if (this.state.busy) return;
    if (slot !== this.state.activeSlot && this.#pages.has(slot)) this.choosePage(slot);
    if (this.state.model.keys.includes(key)) this.selectSwitch(key);
  }

  // Pages

  #title(text: string) {
    return setting(this.state.read(text), "page_name");
  }

  #makePage(text: string, savedSlot: number | null, placeholder = false) {
    return pageDraft({ text, title: this.#title(text), baseline: { text, slot: savedSlot }, placeholder });
  }

  selectPage(slot: number) {
    const { state } = this;
    this.history.endTyping();
    state.activeSlot = slot;
    state.validation = null;
    state.text = this.#pages.get(slot)!.text;
    state.selectedKey = "1";
    state.gesture = "short_dw";
    state.step = 1;
    this.#autosave.schedule();
  }

  /** Selects a page from the picker. */
  choosePage(slot: number) {
    this.selectPage(slot);
    this.#status("");
  }

  #startPage(slot: number, placeholder = false, text = defaultPage) {
    this.#pages.set(slot, this.#makePage(text, placeholder ? slot : null, placeholder));
    this.selectPage(slot);
  }

  #freeSlot() {
    for (let slot = 0; slot < pageLimit; slot += 1) if (!this.#pages.has(slot)) return slot;
    return null;
  }

  /** The active page, when it is the untouched blank page that a new page may replace. */
  #replaceablePlaceholder() {
    const page = this.#pages.get(this.state.activeSlot);
    return Boolean(page?.placeholder) && !this.state.isDirty(this.state.activeSlot);
  }

  createPage(starter = false) {
    const { state } = this;
    const slot = this.#replaceablePlaceholder() ? state.activeSlot : this.#freeSlot();
    if (slot === null) {
      this.#status("All 100 page slots are open. Close a page to add another.", true);
      return;
    }
    this.#remember();
    state.navigation = null;
    this.#startPage(slot, false, starter ? captainModels.starter(state.model) : defaultPage);
    if (starter) state.gesture = "short_up";
    const description = starter ? " from the " + state.model.name + " starter preset" : "";
    this.#status("Created " + fileName(slot) + description + ".");
  }

  closePage() {
    const { state } = this;
    const closed = state.activeSlot;
    if (state.isDirty(closed) && !window.confirm("Discard changes to " + fileName(closed) + "?")) return;
    this.#remember();
    this.#pages.delete(closed);
    state.navigation = null;
    if (this.#pages.size) {
      const slots = state.pageNumbers;
      this.selectPage(slots.find((slot) => slot > closed) ?? slots.at(-1)!);
    } else this.#startPage(0, true);
    this.#status("Closed " + fileName(closed) + ".");
  }

  moveSlot(target: number) {
    const { state } = this;
    if (this.#pages.has(target)) {
      this.#status(fileName(target) + " is already open. Choose a free slot.", true);
      return false;
    }
    this.#remember();
    const page = this.#pages.get(state.activeSlot)!;
    page.placeholder = false;
    this.#pages.delete(state.activeSlot);
    this.#pages.set(target, page);
    state.activeSlot = target;
    state.navigation = null;
    this.#autosave.schedule();
    this.#status("Moved to " + fileName(target) + ". Review page links to this slot.");
    return true;
  }

  async openFiles(files: File[]) {
    const { state } = this;
    if (state.busy) return;
    state.busy = true;
    try {
      const namedSlot = (name: string) => {
        const match = /^page(\d+)\.txt$/i.exec(name);
        return match ? Number(match[1]) : null;
      };
      // Allocate named slots before assigning filenames without a slot.
      const ordered = [...files.filter((file) => namedSlot(file.name) !== null),
        ...files.filter((file) => namedSlot(file.name) === null)];
      const skipped: string[] = [];
      const converted: string[] = [];
      const opened: { slot: number; name: string }[] = [];
      const readable: { name: string; named: number | null; text: string }[] = [];
      for (const file of ordered) {
        const named = namedSlot(file.name);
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
        readable.push({ name: file.name, named, text: text.replace(/\r\n?/g, "\n") });
      }
      for (const { name, named, text } of readable) {
        const replacePlaceholder = this.#replaceablePlaceholder();
        const slot = named ?? (replacePlaceholder ? state.activeSlot : this.#freeSlot());
        if (slot === null || (this.#pages.has(slot) && !(replacePlaceholder && slot === state.activeSlot))) {
          skipped.push(name + (slot === null ? " has no free slot." : " conflicts with open " + fileName(slot) + "."));
          continue;
        }
        if (!opened.length) this.#remember();
        if (replacePlaceholder) this.#pages.delete(state.activeSlot);
        this.#pages.set(slot, this.#makePage(text, name === fileName(slot) ? slot : null));
        if (replacePlaceholder) this.selectPage(slot);
        opened.push({ slot, name });
      }
      if (opened.length) {
        state.navigation = null;
        this.selectPage(opened[0].slot);
      }
      const imported = opened.length === 1 ? "Opened " + opened[0].name + "." :
        opened.length ? "Opened " + opened.length + " pages." : "";
      const issues = skipped.length > 3 ? [...skipped.slice(0, 3), (skipped.length - 3) + " more skipped."] : skipped;
      const otherWarnings = opened.filter(({ slot }) => slot !== state.activeSlot &&
        captainModels.unavailableKeys(state.model, state.read(this.#pages.get(slot)!.text).sections).length).length;
      const warning = otherWarnings ? "Switch assignments need review in " + otherWarnings +
        (otherWarnings === 1 ? " other imported page." : " other imported pages.") : "";
      const encoding = converted.length ? "Converted " + converted.slice(0, 3).join(", ") +
        (converted.length > 3 ? " and " + (converted.length - 3) + " more" : "") +
        " from a non-UTF-8 encoding. Check names for wrong characters." : "";
      this.#status([imported, ...issues, warning, encoding].filter(Boolean).join(" "),
        Boolean(skipped.length || converted.length));
    } finally {
      state.busy = false;
    }
  }

  // History

  #snapshot(): Snapshot {
    const { state } = this;
    return { activeSlot: state.activeSlot, selectedKey: state.selectedKey, gesture: state.gesture, step: state.currentStep,
      pages: [...this.#pages].map(([slot, page]) => [slot, { ...page }]) };
  }

  #remember(typing = false) {
    this.history.record(this.#snapshot(), typing);
  }

  restoreEdit(redo: boolean) {
    const { state } = this;
    if (state.busy) return;
    const revision = this.history.step(this.#snapshot(), redo);
    if (!revision) return;
    this.#pages.clear();
    for (const [slot, page] of revision.pages) this.#pages.set(slot, pageDraft(page));
    state.navigation = null;
    this.selectPage(revision.activeSlot);
    if (state.model.keys.includes(revision.selectedKey)) state.selectedKey = revision.selectedKey;
    state.gesture = revision.gesture;
    state.step = revision.step || 1;
    this.#status(redo ? "Redid editor change." : "Undid editor change.");
  }

  // Session

  #session(): EditorSession | null {
    const { state } = this;
    if (this.#pages.size === 1 && this.#pages.get(0)?.placeholder) return null;
    return { activeSlot: state.activeSlot, selectedKey: state.selectedKey,
      pages: [...this.#pages].map(([slot, { text, baseline, placeholder, setupSlot }]) =>
        [slot, { text, baseline: { ...baseline }, placeholder, ...(setupSlot === undefined ? {} : { setupSlot }) }]) };
  }

  #restorePages(saved: EditorSession | null) {
    if (!Array.isArray(saved?.pages) || !saved.pages.length || saved.pages.length > pageLimit) return null;
    const isSlot = (slot: unknown): slot is number => Number.isInteger(slot) && (slot as number) >= 0 && (slot as number) < pageLimit;
    const restored = new Map<number, PageDraft>();
    for (const [slot, entry] of saved.pages) {
      if (!isSlot(slot) || restored.has(slot) || typeof entry?.text !== "string" ||
          typeof entry.baseline?.text !== "string" || (entry.baseline.slot !== null && !isSlot(entry.baseline.slot)) ||
          (entry.setupSlot !== undefined && !isSlot(entry.setupSlot))) return null;
      const page = this.#makePage(entry.text, entry.baseline.slot, entry.placeholder === true);
      page.baseline.text = entry.baseline.text;
      if (entry.setupSlot !== undefined) page.setupSlot = entry.setupSlot;
      restored.set(slot, page);
    }
    if (!restored.has(saved.activeSlot)) return null;
    for (const [slot, page] of restored) this.#pages.set(slot, page);
    return saved.activeSlot;
  }

  // Checks

  #validate(validate: Validator, text: string, slot?: number, inventory?: number[]) {
    const { state } = this;
    const result = validate(exportText(text), slot, inventory);
    for (const { key, line } of captainModels.unavailableKeys(state.model, state.read(text).sections)) {
      result.diagnostics.push({ line, setting: "[key" + key + "]", message: "Switch is unavailable on " + state.model.name + ".",
        warning: true, modelWarning: true });
    }
    return result;
  }

  async checkPage() {
    const validate = await captainValidator;
    const result = validate ? this.#validate(validate, this.state.text) : unavailable();
    this.state.validation = result;
    return result;
  }

  async #checkOpenPages() {
    const { state } = this;
    const validate = await captainValidator;
    if (!validate) {
      state.validation = unavailable();
      state.navigation = { summary: validatorUnavailableMessage, rows: [], more: 0, warnings: 0 };
      return null;
    }
    const slots = state.pageNumbers;
    const results = new Map(slots.map((slot) => [slot, this.#validate(validate, this.#pages.get(slot)!.text, slot, slots)]));
    state.navigation = linkReport(results, state.model, (slot) => state.pageLabel(slot));
    return { results, linkWarnings: state.navigation.warnings };
  }

  async checkNavigation() {
    const { state } = this;
    const check = await this.#checkOpenPages();
    if (!check) return;
    const invalid = [...check.results].filter(([, result]) => !result.valid).map(([slot]) => slot);
    state.validation = check.results.get(state.activeSlot)!;
    if (invalid.length && state.navigation) {
      state.navigation = { ...state.navigation,
        summary: state.navigation.summary + " Check " + invalid.map(fileName).join(", ") + "." };
    }
  }

  /** Opens the page and selects the gesture that holds `link`. */
  showLink(slot: number, link: PageLink) {
    const { state } = this;
    this.selectPage(slot);
    state.selectedKey = keyNames[link.key];
    state.gesture = eventGestures[link.event];
    state.step = link.step;
    this.#view?.focusSwitch();
  }

  #focusError(result: ValidationResult) {
    const firstError = result.diagnostics.find((diagnostic) => !diagnostic.warning);
    if (firstError?.line) this.#view?.showSourceLine(firstError.line);
    else this.#view?.focusCheck();
  }

  // Downloads

  async downloadPage() {
    const { state } = this;
    const result = await this.checkPage();
    if (!result.valid) {
      this.#focusError(result);
      return;
    }
    if (this.#view && !this.#view.checkFields()) return;
    const filename = fileName(state.activeSlot);
    downloadFile(filename, new Blob([exportText(state.text)], { type: "text/plain;charset=utf-8" }));
    state.markSaved(state.activeSlot);
    this.#autosave.schedule();
    this.#status("Downloaded " + filename + ". Copy it to OPENCP/supersetup and eject the drive.");
  }

  async downloadAll() {
    const { state } = this;
    const check = await this.#checkOpenPages();
    if (!check) return;
    const invalid = [...check.results].find(([, result]) => !result.valid);
    if (invalid) {
      const [slot, result] = invalid;
      this.selectPage(slot);
      state.validation = result;
      this.#status("Fix firmware errors in " + fileName(slot) + " before downloading.", true);
      this.#focusError(result);
      return;
    }
    if (this.#view && !this.#view.checkFields()) return;
    state.validation = check.results.get(state.activeSlot)!;
    const encoder = new TextEncoder();
    const entries = state.pageNumbers.map((slot) => ({
      name: "supersetup/" + fileName(slot), bytes: encoder.encode(exportText(this.#pages.get(slot)!.text)),
    }));
    const usage = setupUsage(entries.map(({ name, bytes }) => [name, bytes]));
    downloadFile("open-captain-pages.zip", makeZipArchive(entries));
    for (const slot of this.#pages.keys()) state.markSaved(slot);
    this.#autosave.schedule();
    // Only the 10s has a persistent drive; the other models run the 64 KiB RAM trial.
    const capacity = state.model.id === "10s" ? 512 : 64;
    const warnings = [
      check.linkWarnings ? "Review the page navigation warnings." : "",
      [...check.results.values()].some((result) => result.diagnostics.some((diagnostic) => diagnostic.modelWarning)) ?
        "Some pages use switches unavailable on " + state.model.name + "." : "",
      usage > volumeDataBytes(capacity) ? "The pages exceed the " + capacity + " KiB " + state.model.name +
        " setup drive. Copy a subset." : "",
    ].filter(Boolean);
    this.#status(["Downloaded " + entries.length + (entries.length === 1 ? " page." : " pages."),
      "Extract the ZIP and copy the page files to OPENCP/supersetup.", ...warnings].join(" "), Boolean(warnings.length));
  }
}

function unavailable(): ValidationResult {
  return { valid: false, diagnostics: [{ message: validatorUnavailableMessage }] };
}
