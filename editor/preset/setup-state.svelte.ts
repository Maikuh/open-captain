import { encodePage, decodePage, markerName, pagePath, setupPageSlot, setupPath, setupUsage, volumeDataBytes,
  type Bytes, type SetupFiles } from "../lib/setup-files.ts";
import { captainValidator, validatorUnavailableMessage } from "../lib/validator.ts";
import { exportText, fileName, type EditorState, type PageDraft } from "./editor-state.svelte.ts";

/** The form the editor session keeps in IndexedDB. */
export interface StoredSetup {
  name: string;
  files: [string, Bytes][];
}

export interface LoadedSetup {
  files: SetupFiles;
  pageText: Map<number, string>;
  stored: StoredSetup;
  /** Pages that are not UTF-8; they stay in the backups but do not open. */
  unreadable: number;
}

/** The editor commands that opening a setup drives, supplied by `PresetController`. */
export interface SetupHost {
  makePage(text: string, slot: number): PageDraft;
  selectPage(slot: number): void;
  startPage(slot: number, placeholder: boolean): void;
  downloadFile(name: string, blob: Blob): void;
  pagesChanged(): void;
  resetHistory(): void;
}

/** A setup is a full OPENCP drive copy, kept so backups and restores include its other files. */
export class SetupState {
  loaded = $state.raw<LoadedSetup | null>(null);
  private editor: EditorState;
  private host: SetupHost;

  constructor(editor: EditorState, host: SetupHost) {
    this.editor = editor;
    this.host = host;
  }

  current() {
    return this.loaded?.stored ?? null;
  }

  load(files: SetupFiles, stored: StoredSetup) {
    const pageText = new Map<number, string>();
    let unreadable = 0;
    for (const [path, bytes] of files) {
      const slot = setupPageSlot(path);
      if (slot === null) continue;
      try {
        pageText.set(slot, decodePage(bytes));
      } catch {
        unreadable += 1;
      }
    }
    this.loaded = { files, pageText, stored, unreadable };
  }

  restore(stored: unknown) {
    const candidate = stored as StoredSetup | null;
    const valid = typeof candidate?.name === "string" && Array.isArray(candidate.files) &&
      candidate.files.every(([path, bytes]) => setupPath(path) === path && bytes instanceof Uint8Array) &&
      candidate.files.some(([path]) => path === markerName);
    if (valid) this.load(new Map(candidate.files), candidate);
  }

  /** Replaces the open pages with the setup's pages. */
  open(files: SetupFiles, name: string) {
    this.load(files, { name, files: [...files] });
    const { pages } = this.editor;
    this.host.resetHistory();
    pages.clear();
    this.editor.navigation = null;
    for (const [slot, text] of this.loaded!.pageText) {
      const page = this.host.makePage(text, slot);
      page.setupSlot = slot;
      pages.set(slot, page);
    }
    if (pages.size) this.host.selectPage(this.editor.pageNumbers[0]);
    else this.host.startPage(0, true);
    const count = pages.size;
    const unreadable = this.loaded!.unreadable;
    const text = "Opened " + count + (count === 1 ? " page from " : " pages from ") + name + "." +
      (unreadable ? " " + unreadable + " unreadable page files were kept in the backup." : "");
    this.editor.status = { text, error: Boolean(unreadable) };
    return this.editor.status;
  }

  /** The loaded setup with the open pages' edits, moves and new pages applied. */
  async edited() {
    const { files: original, pageText } = this.loaded!;
    const files = new Map(original);
    const changes: [number, string][] = [];
    for (const [slot, page] of this.editor.pages) {
      if (page.placeholder) continue;
      if (slot === page.setupSlot && page.text === pageText.get(slot)) continue;
      if (page.setupSlot !== undefined) files.delete(pagePath(fileName(page.setupSlot)));
      changes.push([slot, exportText(page.text)]);
    }
    for (const [slot, text] of changes) files.set(pagePath(fileName(slot)), encodePage(text));
    const slots = [...files.keys()].map(setupPageSlot).filter((slot) => slot !== null);
    await validateEdits(changes, slots);
    if (setupUsage(files) > volumeDataBytes(512)) throw new Error("The edited setup does not fit the 512 KiB setup drive.");
    return files;
  }

  markEditedSaved() {
    for (const [slot, page] of this.editor.pages) if (!page.placeholder) this.editor.markSaved(slot);
    this.host.pagesChanged();
  }
}

/** Throws on the first page the firmware would reject; `inventory` is every page slot after the change. */
export async function validateEdits(changes: [number, string][], inventory: number[]) {
  if (!changes.length) return;
  const validate = await captainValidator;
  if (!validate) throw new Error(validatorUnavailableMessage);
  for (const [slot, text] of changes) {
    const result = validate(text, slot, inventory);
    if (!result.valid) {
      const error = result.diagnostics.find((diagnostic) => !diagnostic.warning);
      throw new Error("Fix " + fileName(slot) + " first. " + (error?.message ?? "Check the page in the editor."));
    }
  }
}
