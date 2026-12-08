import { captainValidator } from "./lib/validator.ts";
import { makeZipArchive, readZipDirectory } from "./lib/zip.ts";

export function mountSetup(editor) {
  const {
    byId, pages, driveCapacity, setStatus, fileName, makePage, clearNavigation, isDirty,
    selectPage, startPage, pageNumbers, exportText, validatorUnavailable, downloadFile,
    markSaved, renderPagePicker, resetHistory,
  } = editor;

  const setupDialog = byId("setup-dialog");
  const setupFolder = byId("setup-folder");
  const restoreFolder = byId("restore-folder");
  const setupZip = byId("setup-zip");
  const setupStatus = byId("setup-status");
  const setupPreview = byId("setup-preview");
  const setupRestore = byId("setup-restore");
  const applyDialog = byId("apply-dialog");
  const applyStatus = byId("apply-status");
  const applyChanges = byId("apply-changes");
  const applyChoose = byId("apply-choose");
  const applyConfirm = byId("apply-confirm");
  const applyClose = byId("apply-close");
  const applyCapacity = byId("apply-capacity");
  const applyCapacityLabel = byId("apply-capacity-label");
  const markerName = "OPENCP.ID";
  const folderPickerAvailable = "webkitdirectory" in setupFolder;
  const setupEncoder = new TextEncoder();
  const setupDecoder = new TextDecoder("utf-8", { fatal: true });
  const setupControls = ["setup-open-folder", "setup-open-zip", "setup-backup",
    "setup-edited-backup", "setup-compare", "destination-backup", "setup-restore"].map(byId);
  let setup;
  let restore;
  let setupSession = 0;
  let setupBusy = false;
  let applyPreview;
  let applyRoot;
  let applyBusy = false;

  function setupPath(path) {
    if (/^(?:supersetup\/page(?:0|[1-9]\d?)|timeengine\/timetrack[1-9]\d?)\.txt$/i.test(path)) {
      return path.toLowerCase();
    }
    if (/^(?:OPENCP\.ID|(?:STATE|EXPCAL[01])\.BIN|(?:MCLOCK|TAPLED|TRKSYNC|WIRELESS)\.(?:BIN|BAK))$/i.test(path)) {
      return path.toUpperCase();
    }
    return null;
  }

  function setupPageSlot(path) {
    const match = /^supersetup\/page(\d+)\.txt$/.exec(path);
    return match ? Number(match[1]) : null;
  }

  function sameFile(first, second) {
    return first.length === second.length && first.every((byte, i) => byte === second[i]);
  }

  async function readSetup(entries) {
    const markers = entries.filter(({ name }) => /^(?:[^/]+\/)?OPENCP\.ID$/i.test(name));
    if (markers.length !== 1 || markers[0].size !== 6 ||
        !sameFile(await markers[0].read(), setupEncoder.encode("OPEN1\n"))) {
      throw new Error("Choose one Open Captain setup containing a valid OPENCP.ID file.");
    }
    const prefix = markers[0].name.slice(0, -markerName.length);
    const files = new Map();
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

  function setupFolderEntries(files) {
    return files.map((file) => ({ name: file.webkitRelativePath, size: file.size,
      read: async () => new Uint8Array(await file.arrayBuffer()) }));
  }

  function reportSetup(message, error = false) {
    setupStatus.textContent = message;
    setupStatus.toggleAttribute("data-error", error);
  }

  function clearRestore() {
    restore = null;
    setupPreview.hidden = true;
  }

  async function withSetupControls(work) {
    if (setupBusy) return;
    const session = setupSession;
    const stillOpen = () => setupDialog.open && session === setupSession;
    setupBusy = true;
    setupDialog.setAttribute("aria-busy", "true");
    for (const control of setupControls) control.disabled = true;
    reportSetup("Reading setup files…");
    try {
      await work(stillOpen);
    } catch (error) {
      if (stillOpen()) reportSetup(error.message, true);
    } finally {
      setupBusy = false;
      setupDialog.removeAttribute("aria-busy");
      for (const control of setupControls) control.disabled = false;
      if (setupDialog.open && session !== setupSession) reportSetup("");
    }
  }

  function openSetup(files, name) {
    if ([...pages].some(([number, page]) => isDirty(number, page)) &&
        !window.confirm("Replace the open pages and discard their unsaved edits?")) {
      reportSetup("Kept the open pages.");
      return;
    }
    const unreadable = loadSetup(files, { name, files: [...files] });
    resetHistory();
    pages.clear();
    clearNavigation();
    for (const [number, text] of setup.pageText) {
      const page = makePage(text, number);
      page.setupSlot = number;
      pages.set(number, page);
    }
    const count = pages.size;
    if (count) selectPage(pageNumbers()[0]);
    else startPage(0, true);
    const summary = "Opened " + count + (count === 1 ? " page from " : " pages from ") + name + ".";
    const warning = unreadable ? " " + unreadable + " unreadable page files were kept in the backup." : "";
    reportSetup(summary + warning, Boolean(unreadable));
    setStatus(summary + warning, Boolean(unreadable));
  }

  // `stored` is the form the editor session keeps in IndexedDB. Returns the number of unreadable pages.
  function loadSetup(files, stored) {
    setup = { files, pageText: new Map(), stored };
    let unreadable = 0;
    for (const [path, bytes] of files) {
      const number = setupPageSlot(path);
      if (number === null) continue;
      try {
        setup.pageText.set(number, setupDecoder.decode(bytes).replace(/\r\n?/g, "\n"));
      } catch {
        unreadable += 1;
      }
    }
    clearRestore();
    byId("setup-loaded").hidden = false;
    byId("setup-source").textContent = stored.name + " · " + (files.size - 1) + " setup files";
    return unreadable;
  }

  function restoreSetup(stored) {
    const valid = typeof stored?.name === "string" && Array.isArray(stored.files) &&
      stored.files.every(([path, bytes]) => setupPath(path) === path && bytes instanceof Uint8Array) &&
      stored.files.some(([path]) => path === markerName);
    if (valid) loadSetup(new Map(stored.files), stored);
  }

  async function editedSetup() {
    const files = new Map(setup.files);
    const changes = [];
    for (const [number, page] of pages) {
      if (page.placeholder) continue;
      if (number === page.setupSlot && page.text === setup.pageText.get(number)) continue;
      if (page.setupSlot !== undefined) files.delete("supersetup/" + fileName(page.setupSlot));
      changes.push([number, exportText(page.text)]);
    }
    for (const [number, text] of changes) files.set("supersetup/" + fileName(number), setupEncoder.encode(text));
    const numbers = [...files.keys()].map(setupPageSlot).filter((number) => number !== null);
    await validateEdits(changes, numbers);
    const size = [...files.values()].reduce((total, bytes) => total + bytes.length, 0);
    if (size > driveCapacity) throw new Error("The edited setup exceeds 512 KiB.");
    return files;
  }

  async function validateEdits(changes, numbers) {
    if (changes.length) {
      const validate = await captainValidator;
      if (!validate) throw new Error(validatorUnavailable().diagnostics[0].message);
      for (const [number, text] of changes) {
        const result = validate(text, number, numbers);
        const error = result.diagnostics.find((diagnostic) => !diagnostic.warning);
        if (!result.valid) {
          throw new Error("Fix " + fileName(number) + " first. " + (error?.message ?? "Check the page in the editor."));
        }
      }
    }
  }

  function downloadSetup(name, files) {
    downloadFile(name, setupArchive(files));
  }

  function setupArchive(files) {
    const entries = [...files].sort(([first], [second]) => first.localeCompare(second))
      .map(([path, bytes]) => ({ name: path, bytes }));
    return makeZipArchive(entries);
  }

  function previewRestore(destination, desired, name) {
    const changes = byId("setup-changes");
    changes.replaceChildren();
    const writes = new Map();
    let removals = 0;
    let unchanged = 0;
    const paths = [...new Set([...desired.keys(), ...destination.keys()])].sort();
    for (const path of paths) {
      if (path === markerName) continue;
      const wanted = desired.get(path);
      const existing = destination.get(path);
      if (existing && wanted && sameFile(existing, wanted)) {
        unchanged += 1;
        continue;
      }
      const row = document.createElement("li");
      row.textContent = (wanted ? (existing ? "Replace " : "Add ") : "Remove ") + path;
      if (wanted) writes.set(path, wanted);
      else {
        removals += 1;
        row.setAttribute("data-removal", "");
      }
      changes.append(row);
    }
    restore = { destination, writes };
    byId("setup-destination").textContent = name + " · " + unchanged + " unchanged";
    byId("setup-restore-instructions").textContent = !writes.size && !removals ? "This setup already matches." :
      ["Back up the destination before applying these changes.",
        removals ? "Remove the listed files from OPENCP." : "",
        writes.size ? "Extract the restore ZIP and copy its files into their matching locations on OPENCP." : "",
      ].filter(Boolean).join(" ");
    setupRestore.hidden = !writes.size;
    setupPreview.hidden = false;
    reportSetup("Compared setup files by content.");
  }

  byId("setup-open-folder").hidden = byId("setup-compare").hidden = !folderPickerAvailable;
  byId("open-setup").addEventListener("click", () => {
    setupSession += 1;
    clearRestore();
    reportSetup(setupBusy ? "Waiting for the previous file read…" : folderPickerAvailable ? "" :
      "This browser can open backups as ZIP files. Use a browser with folder selection to compare a drive.");
    setupDialog.showModal();
  });
  byId("setup-open-folder").addEventListener("click", () => setupFolder.click());
  byId("setup-open-zip").addEventListener("click", () => setupZip.click());
  byId("setup-compare").addEventListener("click", () => restoreFolder.click());

  setupFolder.addEventListener("change", () => {
    const entries = setupFolderEntries([...setupFolder.files]);
    setupFolder.value = "";
    if (!entries.length) return;
    void withSetupControls(async (stillOpen) => {
      const files = await readSetup(entries);
      if (stillOpen()) openSetup(files, entries[0].name.split("/")[0]);
    });
  });

  setupZip.addEventListener("change", () => {
    const [file] = setupZip.files;
    setupZip.value = "";
    if (!file) return;
    void withSetupControls(async (stillOpen) => {
      if (file.size > 4 * driveCapacity) throw new Error("Choose an Open Captain setup ZIP up to 2 MiB.");
      const files = await readSetup(readZipDirectory(await file.arrayBuffer()));
      if (stillOpen()) openSetup(files, file.name);
    });
  });

  restoreFolder.addEventListener("change", () => {
    const entries = setupFolderEntries([...restoreFolder.files]);
    restoreFolder.value = "";
    if (!entries.length) return;
    clearRestore();
    void withSetupControls(async (stillOpen) => {
      const [destination, desired] = await Promise.all([readSetup(entries), editedSetup()]);
      if (stillOpen()) previewRestore(destination, desired, entries[0].name.split("/")[0]);
    });
  });

  byId("setup-backup").addEventListener("click", () => {
    downloadSetup("open-captain-backup.zip", setup.files);
    reportSetup("Downloaded the original setup backup.");
  });

  byId("setup-edited-backup").addEventListener("click", () => {
    void withSetupControls(async (stillOpen) => {
      const files = await editedSetup();
      if (!stillOpen()) return;
      downloadSetup("open-captain-edited-backup.zip", files);
      for (const number of pages.keys()) if (!pages.get(number).placeholder) markSaved(number);
      renderPagePicker();
      reportSetup("Downloaded the edited setup backup.");
    });
  });

  byId("destination-backup").addEventListener("click", () => {
    downloadSetup("open-captain-destination-backup.zip", restore.destination);
    reportSetup("Downloaded the destination backup.");
  });

  setupRestore.addEventListener("click", () => {
    downloadSetup("open-captain-restore.zip", restore.writes);
    reportSetup("Downloaded the restore files. Use the preview to apply them to OPENCP.");
  });

  async function readDrive(root) {
    const entries = [];
    const pageHandles = new Map();
    let presetDirectory;
    let capacity = 0;
    async function collect(handle, name) {
      if (handle.kind !== "file" || !setupPath(name)) return;
      const file = await handle.getFile();
      entries.push({ name, size: file.size, read: async () => new Uint8Array(await file.arrayBuffer()) });
      const slot = setupPageSlot(name.toLowerCase());
      if (slot !== null) pageHandles.set(slot, handle);
    }
    for await (const [name, handle] of root.entries()) {
      const directory = name.toLowerCase();
      if (handle.kind === "directory" && (directory === "supersetup" || directory === "timeengine")) {
        if (directory === "supersetup") {
          if (presetDirectory) throw new Error("The setup has more than one supersetup folder.");
          presetDirectory = handle;
        }
        for await (const [fileName, file] of handle.entries()) await collect(file, directory + "/" + fileName);
      } else if (handle.kind === "file" && directory === "volume.id") {
        const file = await handle.getFile();
        if (file.size <= 4) {
          const value = (await file.text()).trim();
          if (value === "64" || value === "512") capacity = Number(value);
        }
      } else await collect(handle, name);
    }
    const files = await readSetup(entries);
    if (!presetDirectory) throw new Error("The selected drive is missing its supersetup folder.");
    return { files, presetDirectory, pageHandles, capacity };
  }

  function showApplyStatus(message, error = false) {
    applyStatus.textContent = message;
    applyStatus.toggleAttribute("data-error", error);
  }

  function clearApplyPreview() {
    applyPreview = null;
    applyChanges.replaceChildren();
    applyChanges.hidden = applyConfirm.hidden = true;
  }

  async function withApplyControls(work) {
    if (applyBusy) return;
    applyBusy = applyChoose.disabled = applyConfirm.disabled = applyClose.disabled = applyCapacity.disabled = true;
    try {
      await work();
    } catch (error) {
      if (applyDialog.open) showApplyStatus(error.message, true);
    } finally {
      applyBusy = applyChoose.disabled = applyConfirm.disabled = applyClose.disabled = applyCapacity.disabled = false;
    }
  }

  async function previewApply(root) {
    if (![...pages.values()].some((page) => !page.placeholder)) {
      throw new Error("Open or create a preset page before applying changes.");
    }
    const drive = await readDrive(root);
    if (!applyDialog.open) return;
    applyCapacityLabel.hidden = drive.capacity !== 0;
    const capacity = drive.capacity || Number(applyCapacity.value);
    const inventory = new Set(drive.pageHandles.keys());
    const changes = [];
    let size = [...drive.files.values()].reduce((total, bytes) => total + bytes.length, 0);
    for (const slot of pageNumbers()) {
      const page = pages.get(slot);
      if (page.placeholder) continue;
      const path = "supersetup/" + fileName(slot);
      const before = drive.files.get(path);
      const text = exportText(page.text);
      const bytes = setupEncoder.encode(text);
      if (before) {
        let previousText;
        try { previousText = exportText(setupDecoder.decode(before).replace(/\r\n?/g, "\n")); }
        catch { /* Preserve the original bytes in the backup if this page is replaced. */ }
        if (text === previousText) continue;
      }
      inventory.add(slot);
      size += bytes.length - (before?.length ?? 0);
      changes.push({ slot, path, before, text, bytes });
    }
    if (size > capacity * 1024) throw new Error("The edited setup exceeds the " + capacity + " KiB setup drive.");
    await validateEdits(changes.map(({ slot, text }) => [slot, text]), [...inventory]);
    if (!applyDialog.open) return;
    if (!changes.length) {
      showApplyStatus("The open pages already match " + root.name + ".");
      return;
    }
    applyPreview = { root, drive, changes };
    for (const { path, before } of changes) {
      const item = document.createElement("li");
      item.textContent = (before ? "Replace " : "Add ") + path;
      applyChanges.append(item);
    }
    applyChanges.hidden = applyConfirm.hidden = false;
    showApplyStatus("Review the changes for " + root.name + ". Save a backup on your computer before writing.");
  }

  async function writeFile(handle, data) {
    const stream = await handle.createWritable({ mode: "exclusive" });
    try {
      await stream.write(data);
      await stream.close();
    } catch (error) {
      await stream.abort().catch(() => {});
      throw error;
    }
  }

  async function applyPage(drive, change) {
    const { slot, before, bytes } = change;
    const name = fileName(slot);
    const existing = drive.pageHandles.get(slot);
    const current = await drive.presetDirectory.getFileHandle(existing?.name ?? name).catch((error) => {
      if (error.name !== "NotFoundError") throw error;
      return null;
    });
    if (Boolean(current) !== Boolean(before) ||
        (current && !sameFile(new Uint8Array(await (await current.getFile()).arrayBuffer()), before))) {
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

  byId("apply-setup").hidden = typeof window.showDirectoryPicker !== "function" ||
    typeof window.showSaveFilePicker !== "function";
  byId("apply-setup").addEventListener("click", () => {
    clearApplyPreview();
    applyRoot = null;
    applyCapacity.value = "64";
    applyCapacityLabel.hidden = true;
    showApplyStatus("");
    applyDialog.showModal();
    applyChoose.focus();
  });
  applyDialog.addEventListener("cancel", (event) => {
    if (applyBusy) event.preventDefault();
  });
  applyChoose.addEventListener("click", () => {
    clearApplyPreview();
    applyRoot = null;
    applyCapacity.value = "64";
    applyCapacityLabel.hidden = true;
    showApplyStatus("");
    void withApplyControls(async () => {
      let root;
      try { root = await window.showDirectoryPicker({ mode: "readwrite", id: "open-captain-setup" }); }
      catch (error) {
        if (error.name === "AbortError") return;
        throw error;
      }
      applyRoot = root;
      await previewApply(root);
    });
  });
  applyCapacity.addEventListener("change", () => {
    if (!applyRoot || applyBusy) return;
    clearApplyPreview();
    void withApplyControls(() => previewApply(applyRoot));
  });
  byId("apply-form").addEventListener("submit", (event) => {
    if (event.submitter !== applyConfirm) return;
    event.preventDefault();
    if (!applyPreview || applyBusy) return;
    const { root, drive, changes } = applyPreview;
    void withApplyControls(async () => {
      let backup;
      try {
        backup = await window.showSaveFilePicker({ id: "open-captain-backup",
          suggestedName: "open-captain-before-apply.zip", excludeAcceptAllOption: true,
          types: [{ description: "Open Captain setup backup", accept: { "application/zip": [".zip"] } }] });
      } catch (error) {
        if (error.name === "AbortError") return;
        throw error;
      }
      if (!applyDialog.open) return;
      if (await root.resolve(backup)) throw new Error("Save the backup outside the selected setup drive.");
      await writeFile(backup, setupArchive(drive.files));
      const fresh = await readDrive(root);
      if (!applyDialog.open) return;
      if (drive.capacity !== fresh.capacity || drive.files.size !== fresh.files.size || [...drive.files].some(([path, bytes]) =>
        !fresh.files.has(path) || !sameFile(bytes, fresh.files.get(path)))) {
        clearApplyPreview();
        throw new Error("The drive changed after the preview. Choose it again to compare the latest files.");
      }
      let applied = 0;
      try {
        for (const change of changes) {
          if (!applyDialog.open) return;
          await applyPage(fresh, change);
          const page = pages.get(change.slot);
          if (page && exportText(page.text) === change.text) markSaved(change.slot);
          applied += 1;
        }
      } catch (error) {
        throw new Error(applied + " of " + changes.length + " pages verified. " +
          error.message + " Reopen the drive to preview the remaining changes.");
      } finally {
        clearApplyPreview();
        renderPagePicker();
      }
      showApplyStatus("Applied " + applied + (applied === 1 ? " page. " : " pages. ") +
        "Eject OPENCP and use the pedal's resume switch to return to play.");
    });
  });

  return { current: () => setup?.stored ?? null, restore: restoreSetup };
}
