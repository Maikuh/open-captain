import { makeZipArchive } from "./zip.ts";

export type Bytes = Uint8Array<ArrayBuffer>;

/** Setup files by their normalized path on the OPENCP drive. */
export type SetupFiles = Map<string, Bytes>;

export interface SetupEntry {
  name: string;
  size: number;
  read(): Promise<Bytes>;
}

export interface Drive {
  files: SetupFiles;
  presetDirectory: FileSystemDirectoryHandle;
  pageHandles: Map<number, FileSystemFileHandle>;
  /** Drive size in KiB from VOLUME.ID, or 0 for older drives without one. */
  capacity: number;
}

export interface RestoreChange {
  path: string;
  action: "Add" | "Replace" | "Remove";
}

export interface RestorePlan {
  changes: RestoreChange[];
  writes: SetupFiles;
  unchanged: number;
}

export const markerName = "OPENCP.ID";
export const driveCapacity = 512 * 1024;
const encoder = new TextEncoder();
const decoder = new TextDecoder("utf-8", { fatal: true });

export function setupPath(path: string) {
  if (/^(?:supersetup\/page(?:0|[1-9]\d?)|timeengine\/timetrack[1-9]\d?)\.txt$/i.test(path)) {
    return path.toLowerCase();
  }
  // Older backups hold one file per setting; the firmware reads them while SETTINGS.BIN is absent.
  if (/^(?:OPENCP\.ID|(?:STATE|EXPCAL[01])\.BIN|(?:SETTINGS|MCLOCK|TAPLED|TRKSYNC|WIRELESS|JACK[12])\.(?:BIN|BAK))$/i.test(path)) {
    return path.toUpperCase();
  }
  if (/^BACKGROUND\.BMP$/i.test(path)) return path.toUpperCase();
  return null;
}

export function setupPageSlot(path: string) {
  const match = /^supersetup\/page(\d+)\.txt$/.exec(path);
  return match ? Number(match[1]) : null;
}

export function pagePath(fileName: string) {
  return "supersetup/" + fileName;
}

export function sameFile(first: Uint8Array, second: Uint8Array) {
  return first.length === second.length && first.every((byte, i) => byte === second[i]);
}

export function encodePage(text: string) {
  return encoder.encode(text);
}

/** Throws on bytes that are not UTF-8. */
export function decodePage(bytes: Uint8Array) {
  return decoder.decode(bytes).replace(/\r\n?/g, "\n");
}

// f_mkfs with the firmware's options gives 512-byte clusters: 117 data clusters on the
// 64 KiB RAM drive and 1,000 on the 512 KiB installed drive.
const clusterBytes = 512;
const dataClusters: Record<number, number> = { 64: 117, 512: 1000 };

/** Bytes a setup drive of `capacityKiB` can hold once its FATs and root directory are set aside. */
export function volumeDataBytes(capacityKiB: number) {
  return (dataClusters[capacityKiB] ?? Math.floor(capacityKiB * 1024 / clusterBytes)) * clusterBytes;
}

/** Cluster bytes the files take on the drive, including the folders that hold them. */
export function setupUsage(files: Iterable<[string, Uint8Array]>) {
  const clusters = (bytes: number) => Math.ceil(bytes / clusterBytes);
  // VOLUME.ID and the .fseventsd folder the firmware creates for macOS.
  let total = 2;
  const folders = new Map<string, number>([["supersetup", 2], ["timeengine", 2]]);
  for (const [path, bytes] of files) {
    total += clusters(bytes.length);
    const [folder, name] = path.split("/");
    // One short entry plus long-name entries of 13 characters each.
    if (name) folders.set(folder, (folders.get(folder) ?? 2) + 1 + Math.ceil(name.length / 13));
  }
  for (const entries of folders.values()) total += clusters(entries * 32);
  return total * clusterBytes;
}

/** Drive size in KiB from the text of a VOLUME.ID file, or 0 when it holds something else. */
function parseCapacity(text: string) {
  const value = text.trim();
  return value === "64" || value === "512" ? Number(value) : 0;
}

/** Drive size in KiB when the entries include VOLUME.ID, or 0. ZIP backups leave it out. */
export async function setupCapacity(entries: SetupEntry[]) {
  const volume = entries.find(({ name, size }) => /^(?:[^/]+\/)?VOLUME\.ID$/i.test(name) && size <= 4);
  return volume ? parseCapacity(new TextDecoder().decode(await volume.read())) : 0;
}

/** Says when the setup is too big for a drive of a known size, or returns "". */
export function capacityWarning(files: SetupFiles, capacityKiB: number) {
  return capacityKiB && setupUsage(files) > volumeDataBytes(capacityKiB)
    ? "This setup does not fit a " + capacityKiB + " KiB drive." : "";
}

export async function readSetup(entries: SetupEntry[]): Promise<SetupFiles> {
  const markers = entries.filter(({ name }) => /^(?:[^/]+\/)?OPENCP\.ID$/i.test(name));
  if (markers.length !== 1 || markers[0].size !== 6 ||
      !sameFile(await markers[0].read(), encoder.encode("OPEN1\n"))) {
    throw new Error("Choose one Open Captain setup containing a valid OPENCP.ID file.");
  }
  const prefix = markers[0].name.slice(0, -markerName.length);
  const files: SetupFiles = new Map();
  let total = 0;
  for (const entry of entries) {
    if (!entry.name.startsWith(prefix)) continue;
    const name = setupPath(entry.name.slice(prefix.length));
    if (!name) continue;
    if (files.has(name)) throw new Error("The setup contains more than one " + name + ".");
    total += entry.size;
    if (total > driveCapacity) throw new Error("The setup files exceed 512 KiB.");
    files.set(name, await entry.read());
  }
  return files;
}

export function folderEntries(files: File[]): SetupEntry[] {
  return files.map((file) => ({ name: file.webkitRelativePath, size: file.size,
    read: async () => new Uint8Array(await file.arrayBuffer()) }));
}

export function setupArchive(files: SetupFiles) {
  const entries = [...files].sort(([first], [second]) => first.localeCompare(second))
    .map(([path, bytes]) => ({ name: path, bytes }));
  return makeZipArchive(entries);
}

export function planRestore(destination: SetupFiles, desired: SetupFiles): RestorePlan {
  const changes: RestoreChange[] = [];
  const writes: SetupFiles = new Map();
  let unchanged = 0;
  for (const path of [...new Set([...desired.keys(), ...destination.keys()])].sort()) {
    if (path === markerName) continue;
    const wanted = desired.get(path);
    const existing = destination.get(path);
    if (existing && wanted && sameFile(existing, wanted)) {
      unchanged += 1;
      continue;
    }
    changes.push({ path, action: wanted ? (existing ? "Replace" : "Add") : "Remove" });
    if (wanted) writes.set(path, wanted);
  }
  return { changes, writes, unchanged };
}

export async function readDrive(root: FileSystemDirectoryHandle): Promise<Drive> {
  const entries: SetupEntry[] = [];
  const pageHandles = new Map<number, FileSystemFileHandle>();
  let presetDirectory: FileSystemDirectoryHandle | undefined;
  let capacity = 0;
  async function collect(handle: FileSystemHandle, name: string) {
    if (!(handle instanceof FileSystemFileHandle) || !setupPath(name)) return;
    const file = await handle.getFile();
    entries.push({ name, size: file.size, read: async () => new Uint8Array(await file.arrayBuffer()) });
    const slot = setupPageSlot(name.toLowerCase());
    if (slot !== null) pageHandles.set(slot, handle);
  }
  for await (const [name, handle] of root.entries()) {
    const directory = name.toLowerCase();
    if (handle instanceof FileSystemDirectoryHandle && (directory === "supersetup" || directory === "timeengine")) {
      if (directory === "supersetup") {
        if (presetDirectory) throw new Error("The setup has more than one supersetup folder.");
        presetDirectory = handle;
      }
      for await (const [fileName, file] of handle.entries()) await collect(file, directory + "/" + fileName);
    } else if (handle instanceof FileSystemFileHandle && directory === "volume.id") {
      const file = await handle.getFile();
      if (file.size <= 4) capacity = parseCapacity(await file.text());
    } else await collect(handle, name);
  }
  const files = await readSetup(entries);
  if (!presetDirectory) throw new Error("The selected drive is missing its supersetup folder.");
  return { files, presetDirectory, pageHandles, capacity };
}

export function sameDrive(first: Drive, second: Drive) {
  return first.capacity === second.capacity && first.files.size === second.files.size &&
    [...first.files].every(([path, bytes]) => second.files.has(path) && sameFile(bytes, second.files.get(path)!));
}

export async function writeFile(handle: FileSystemFileHandle, data: Blob | Bytes) {
  // Chromium's exclusive mode locks the file against other writers; the DOM typings lack it yet.
  const stream = await handle.createWritable({ mode: "exclusive" } as FileSystemCreateWritableOptions);
  try {
    await stream.write(data);
    await stream.close();
  } catch (error) {
    await stream.abort().catch(() => {});
    throw error;
  }
}

/** Writes one page if the drive still holds `before`, then reads it back. */
export async function writePage(drive: Drive, slot: number, name: string, before: Uint8Array | undefined,
  bytes: Bytes) {
  const existing = drive.pageHandles.get(slot);
  const current = await drive.presetDirectory.getFileHandle(existing?.name ?? name).catch((error) => {
    if (error.name !== "NotFoundError") throw error;
    return null;
  });
  if (Boolean(current) !== Boolean(before) ||
      (current && !sameFile(new Uint8Array(await (await current.getFile()).arrayBuffer()), before!))) {
    throw new Error(name + " changed on the drive. Preview the changes again.");
  }
  const target = current ?? await drive.presetDirectory.getFileHandle(name, { create: true });
  try {
    await writeFile(target, bytes);
  } catch (error) {
    // Creating a new handle can leave an empty file when its write fails.
    if (!current) {
      const file = await target.getFile().catch(() => null);
      if (file?.size === 0) await drive.presetDirectory.removeEntry(name).catch(() => {});
    }
    throw error;
  }
  const saved = new Uint8Array(await (await target.getFile()).arrayBuffer());
  if (!sameFile(saved, bytes)) throw new Error("Could not verify " + name + " after writing.");
}
