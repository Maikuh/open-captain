import type { Bytes } from "./setup-files.ts";

export interface StoredPage {
  text: string;
  baseline: { text: string; slot: number | null };
  placeholder: boolean;
  /** Slot of the page file this page was opened from in the stored setup. */
  setupSlot?: number;
}

export interface EditorSession {
  activeSlot: number;
  selectedKey?: string;
  pages: [number, StoredPage][];
}

export interface StoredSetup {
  name: string;
  files: [string, Bytes][];
  /** KiB size of the drive the setup was read from, when it had a VOLUME.ID. */
  capacity?: number;
}

export interface SessionSnapshot {
  session: EditorSession | null;
  setup: StoredSetup | null;
}

/** Leave `setup` undefined to keep the stored setup as it is. */
export interface SessionWrite {
  session: EditorSession | null;
  setup?: StoredSetup | null;
}

export interface SessionStore {
  load(): Promise<SessionSnapshot>;
  /** Resolves "conflict" without writing when another tab saved since this one last loaded or saved. */
  save(write: SessionWrite): Promise<"saved" | "conflict">;
  /** Accepts what another tab saved, so the next save replaces it. */
  takeOver(): Promise<void>;
}

const databaseName = "open-captain-editor";
const storeName = "session";
const keys = { session: "session", setup: "setup", revision: "revision" } as const;

function settle<T>(request: IDBRequest<T>) {
  return new Promise<T>((resolve, reject) => {
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
}

function finish(transaction: IDBTransaction) {
  return new Promise<void>((resolve, reject) => {
    transaction.oncomplete = () => resolve();
    transaction.onerror = transaction.onabort = () => reject(transaction.error ?? new Error("Storage write aborted."));
  });
}

/** Rejects when IndexedDB is unavailable, such as in some locked-down browsers. */
export async function openSessionStore(indexedDB: IDBFactory = globalThis.indexedDB): Promise<SessionStore> {
  const request = indexedDB.open(databaseName, 1);
  request.onupgradeneeded = () => request.result.createObjectStore(storeName);
  const database = await settle(request);
  // Another tab's newer schema must not be blocked by this one.
  database.onversionchange = () => database.close();
  let revision: string | undefined;

  return {
    async load() {
      const transaction = database.transaction(storeName, "readonly");
      const store = transaction.objectStore(storeName);
      const [session, setup, stored] = await Promise.all([
        settle<EditorSession | undefined>(store.get(keys.session)),
        settle<StoredSetup | undefined>(store.get(keys.setup)),
        settle<string | undefined>(store.get(keys.revision)),
      ]);
      revision = stored;
      return { session: session ?? null, setup: setup ?? null };
    },

    async save({ session, setup }) {
      const transaction = database.transaction(storeName, "readwrite");
      const store = transaction.objectStore(storeName);
      const done = finish(transaction);
      const current = await settle<string | undefined>(store.get(keys.revision));
      if (current !== revision) {
        transaction.abort();
        await done.catch(() => {});
        return "conflict";
      }
      const next = crypto.randomUUID();
      if (session) store.put(session, keys.session);
      else store.delete(keys.session);
      if (setup) store.put(setup, keys.setup);
      else if (setup === null) store.delete(keys.setup);
      store.put(next, keys.revision);
      await done;
      revision = next;
      return "saved";
    },

    async takeOver() {
      const store = database.transaction(storeName, "readonly").objectStore(storeName);
      revision = await settle<string | undefined>(store.get(keys.revision));
    },
  };
}
