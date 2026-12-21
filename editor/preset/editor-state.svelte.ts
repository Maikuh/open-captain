import { SvelteMap } from "svelte/reactivity";
import { captainModels, type DeviceModel } from "../lib/models.ts";
import { emptyPageModel, keyModel, type Gesture } from "../lib/page-model.ts";
import type { PageModel, ValidationResult, Validator } from "../lib/validator.ts";
import type { LinkReport } from "./page-links.ts";

export interface PageDraft {
  text: string;
  /** The page_name setting, shown next to the file name. */
  title: string;
  /** What the page was when last opened or saved; `slot` is null for a page that was never saved. */
  baseline: { text: string; slot: number | null };
  /** The blank page shown when nothing is open; opening or creating a page replaces it. */
  placeholder: boolean;
  /** The slot this page came from in the loaded setup, if any. */
  setupSlot?: number;
}

export interface Status {
  text: string;
  error?: boolean;
}

/** A reactive page, so views follow edits to its text, title and baseline. */
export function pageDraft(page: PageDraft): PageDraft {
  const draft = $state(page);
  return draft;
}

/** Page text as written to a file: the firmware expects a final newline. */
export function exportText(text: string) {
  return text.endsWith("\n") ? text : text + "\n";
}

export function fileName(slot: number) {
  return "page" + slot + ".txt";
}

/** The open pages, the active page and selection that the editor's panels render from. */
export class EditorState {
  pages = new SvelteMap<number, PageDraft>();
  pageNumbers = $derived([...this.pages.keys()].sort((a, b) => a - b));
  /** True while files are being opened; page commands wait until it ends. */
  busy = $state(false);
  status = $state<Status>({ text: "" });
  draftStatus = $state("");
  /** Another tab saved newer drafts and this one has stopped autosaving. */
  draftConflict = $state(false);
  // The stored model is only known in the browser; the editor sets it once mounted.
  model = $state.raw<DeviceModel>(captainModels.models[0]);
  /** Null until the firmware WebAssembly loads; views show defaults until then. */
  firmware = $state.raw<Validator | null>(null);
  /** Configuration text of the active page. */
  text = $state("");
  activeSlot = $state(0);
  selectedKey = $state("1");
  gesture = $state<Gesture>("short_dw");
  /** Cycle step the user picked; `currentStep` clamps it to the switch's cycle length. */
  step = $state(1);
  /** Last firmware check of the active page; cleared when its text or the model changes. */
  validation = $state.raw<ValidationResult | null>(null);
  navigation = $state.raw<LinkReport | null>(null);

  page = $derived(this.#parse(this.text));
  selectedLabel = $derived(captainModels.label(this.model, this.selectedKey));
  stepCount = $derived(keyModel(this.page, this.selectedKey).steps);
  currentStep = $derived(Math.min(this.step, this.stepCount));
  actionSetting = $derived(this.gesture + this.currentStep);

  selectSwitch(key: string) {
    this.selectedKey = key;
    this.step = 1;
  }

  markSaved(slot: number) {
    const page = this.pages.get(slot)!;
    page.baseline.text = page.text;
    page.baseline.slot = slot;
    page.placeholder = false;
  }

  isDirty(slot: number) {
    const page = this.pages.get(slot);
    return Boolean(page) && (page!.text !== page!.baseline.text || slot !== page!.baseline.slot);
  }

  pageLabel(slot: number) {
    const title = this.pages.get(slot)?.title;
    return fileName(slot) + (title ? " · " + title : "");
  }

  #other: { text: string; firmware: Validator | null; page: PageModel } | undefined;

  /** The firmware's model of `text`, which may be another page than the active one. */
  read(text: string) {
    if (text === this.text) return this.page;
    if (this.#other?.text !== text || this.#other.firmware !== this.firmware) {
      this.#other = { text, firmware: this.firmware, page: this.#parse(text) };
    }
    return this.#other.page;
  }

  #parse(text: string) {
    return this.firmware?.read(text) ?? emptyPageModel();
  }
}
