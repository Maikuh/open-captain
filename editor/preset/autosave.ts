import { openSessionStore, type EditorSession, type SessionSnapshot, type SessionStore, type StoredSetup }
  from "../lib/session-store.ts";

// Drafts saved before sessions moved to IndexedDB. Imported once, then removed.
const legacyDraftKey = "open-captain.editor-drafts.v1";

interface AutosaveSource {
  /** Null when only the blank placeholder page is open. */
  session(): EditorSession | null;
  setup(): StoredSetup | null;
  report(message: string): void;
  /** Called when another tab saved over this one, and again once the user has chosen a version. */
  conflict(active: boolean): void;
}

/** Saves the open pages and the loaded setup to IndexedDB shortly after each change. */
export class Autosave {
  #source: AutosaveSource;
  #store: SessionStore | null = null;
  #timer: ReturnType<typeof setTimeout> | undefined;
  #saving: Promise<unknown> | undefined;
  #saveAgain = false;
  #legacy = false;
  #changes = 0;
  #savedChanges = 0;
  /** Undefined when the stored setup is another tab's. */
  #savedSetup: StoredSetup | null | undefined = null;
  #conflict = false;

  constructor(source: AutosaveSource) {
    this.#source = source;
  }

  /** True when every change reached storage. */
  get saved() {
    return Boolean(this.#store) && this.#changes === this.#savedChanges;
  }

  /** Opens storage and returns the stored session, or the legacy drafts when there is none. */
  async load(): Promise<SessionSnapshot & { legacy: boolean }> {
    let stored: SessionSnapshot = { session: null, setup: null };
    try {
      const store = await openSessionStore();
      stored = await store.load();
      this.#store = store;
    } catch {}
    if (stored.session) return { ...stored, legacy: false };
    const legacy = readLegacyDrafts();
    return { session: legacy, setup: stored.setup, legacy: Boolean(legacy) };
  }

  /** Marks the restored state as saved; legacy drafts are written to IndexedDB at once. */
  start(legacy: boolean) {
    this.#savedSetup = this.#source.setup();
    this.#savedChanges = this.#changes;
    if (!this.#store) this.#source.report("Browser autosave is unavailable. Download your pages to keep them.");
    else if (legacy) {
      this.#legacy = true;
      this.#changes += 1;
      void this.save();
    }
  }

  schedule() {
    if (!this.#store) return;
    this.#changes += 1;
    clearTimeout(this.#timer);
    this.#timer = setTimeout(() => this.save(), 250);
  }

  /** Replaces the drafts another tab saved with this tab's. */
  async keepThisVersion() {
    if (!this.#store || !this.#conflict) return;
    try {
      await this.#store.takeOver();
    } catch {
      this.#source.report("Browser storage is unavailable. Download your pages to keep them.");
      return;
    }
    this.#setConflict(false);
    this.#savedSetup = undefined;
    this.#changes += 1;
    await this.save();
  }

  #setConflict(active: boolean) {
    this.#conflict = active;
    this.#source.conflict(active);
  }

  async save() {
    clearTimeout(this.#timer);
    this.#timer = undefined;
    const store = this.#store;
    if (!store || this.#conflict || this.#changes === this.#savedChanges) return;
    if (this.#saving) {
      this.#saveAgain = true;
      return;
    }
    const pending = this.#changes;
    const session = this.#source.session();
    const setup = this.#source.setup();
    const saving = store.save({ session, setup: setup === this.#savedSetup ? undefined : setup });
    this.#saving = saving;
    try {
      if (await saving === "conflict") {
        this.#setConflict(true);
        this.#source.report("Drafts changed in another tab. This tab stops autosaving until you choose a version.");
        return;
      }
      this.#savedChanges = pending;
      this.#savedSetup = setup;
      if (this.#legacy) {
        this.#legacy = false;
        try { window.localStorage.removeItem(legacyDraftKey); } catch {}
      }
      this.#source.report(session ? "Drafts saved in this browser." : "");
    } catch {
      this.#source.report("Browser storage is unavailable or full. Download your pages to keep them.");
    } finally {
      this.#saving = undefined;
      if (this.#saveAgain) {
        this.#saveAgain = false;
        void this.save();
      }
    }
  }
}

function readLegacyDrafts() {
  try {
    const stored = window.localStorage.getItem(legacyDraftKey);
    return stored === null ? null : JSON.parse(stored) as EditorSession;
  } catch {
    return null;
  }
}
