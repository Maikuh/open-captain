"use strict";

function mountSetup(editor) {
  const {
    byId, pages, driveCapacity, setStatus, fileName, makePage, clearNavigation, isDirty,
    selectPage, startPage, pageNumbers, exportText, validatorUnavailable, downloadFile,
    markSaved, renderPagePicker,
  } = editor;

  const setupDialog = byId("setup-dialog");
  const setupFolder = byId("setup-folder");
  const restoreFolder = byId("restore-folder");
  const setupZip = byId("setup-zip");
  const setupStatus = byId("setup-status");
  const setupPreview = byId("setup-preview");
  const setupRestore = byId("setup-restore");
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
    setup = { files, pageText: new Map() };
    pages.clear();
    clearNavigation();
    let unreadable = 0;
    for (const [path, bytes] of files) {
      const number = setupPageSlot(path);
      if (number === null) continue;
      try {
        const text = setupDecoder.decode(bytes).replace(/\r\n?/g, "\n");
        setup.pageText.set(number, text);
        const page = makePage(text, number);
        page.setupSlot = number;
        pages.set(number, page);
      } catch {
        unreadable += 1;
      }
    }
    const count = pages.size;
    if (count) selectPage(pageNumbers()[0]);
    else startPage(0, true);
    clearRestore();
    byId("setup-loaded").hidden = false;
    byId("setup-source").textContent = name + " · " + (files.size - 1) + " setup files";
    const summary = "Opened " + count + (count === 1 ? " page from " : " pages from ") + name + ".";
    const warning = unreadable ? " " + unreadable + " unreadable page files were kept in the backup." : "";
    reportSetup(summary + warning, Boolean(unreadable));
    setStatus(summary + warning, Boolean(unreadable));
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
    if (changes.length) {
      const validate = await captainValidator;
      if (!validate) throw new Error(validatorUnavailable().diagnostics[0].message);
      for (const [number, text] of changes) {
        const result = validate(text, number, numbers);
        const error = result.diagnostics.find((diagnostic) => !diagnostic.warning);
        if (!result.valid) {
          throw new Error("Fix " + fileName(number) + " before exporting. " + (error?.message ?? "Check the page in the editor."));
        }
      }
    }
    const size = [...files.values()].reduce((total, bytes) => total + bytes.length, 0);
    if (size > driveCapacity) throw new Error("The edited setup exceeds 512 KiB.");
    return files;
  }

  function downloadSetup(name, files) {
    const entries = [...files].sort(([first], [second]) => first.localeCompare(second))
      .map(([path, bytes]) => ({ name: path, bytes }));
    downloadFile(name, makeZipArchive(entries));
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
}
