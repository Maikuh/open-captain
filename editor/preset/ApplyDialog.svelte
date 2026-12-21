<script lang="ts">
  import { decodePage, encodePage, pagePath, readDrive, sameDrive, setupArchive, setupUsage, volumeDataBytes, writeFile, writePage,
    type Bytes, type Drive } from "../lib/setup-files.ts";
  import { exportText, fileName, type EditorState, type Status } from "./editor-state.svelte.ts";
  import { validateEdits, type SetupHost } from "./setup-state.svelte.ts";

  interface Change {
    slot: number;
    path: string;
    before?: Bytes;
    text: string;
    bytes: Bytes;
  }

  interface Props {
    editor: EditorState;
    host: SetupHost;
  }

  let { editor, host }: Props = $props();
  let dialog: HTMLDialogElement;
  let chooseButton: HTMLButtonElement;
  let confirmButton: HTMLButtonElement;
  let status = $state<Status>({ text: "" });
  let busy = $state(false);
  let preview = $state.raw<{ root: FileSystemDirectoryHandle; drive: Drive; changes: Change[] } | null>(null);
  let root: FileSystemDirectoryHandle | null = null;
  /** Drives without VOLUME.ID predate it; the user says which size they are. */
  let askCapacity = $state(false);
  let capacity = $state("64");

  function report(text: string, error = false) {
    status = { text, error };
  }

  function reset() {
    preview = null;
    root = null;
    capacity = "64";
    askCapacity = false;
    report("");
  }

  export function show() {
    reset();
    dialog.showModal();
    chooseButton.focus();
  }

  async function withControls(work: () => Promise<void>) {
    if (busy) return;
    busy = true;
    try {
      await work();
    } catch (error) {
      if (dialog.open) report((error as Error).message, true);
    } finally {
      busy = false;
    }
  }

  async function previewApply(root: FileSystemDirectoryHandle) {
    if (!editor.pageNumbers.some((slot) => !editor.pages.get(slot)!.placeholder)) {
      throw new Error("Open or create a preset page before applying changes.");
    }
    const drive = await readDrive(root);
    if (!dialog.open) return;
    askCapacity = drive.capacity === 0;
    const kib = drive.capacity || Number(capacity);
    const inventory = new Set(drive.pageHandles.keys());
    const changes: Change[] = [];
    const prospective = new Map(drive.files);
    for (const slot of editor.pageNumbers) {
      const page = editor.pages.get(slot)!;
      if (page.placeholder) continue;
      const path = pagePath(fileName(slot));
      const before = drive.files.get(path);
      const text = exportText(page.text);
      const bytes = encodePage(text);
      if (before) {
        let previous;
        try { previous = exportText(decodePage(before)); }
        catch { /* Preserve the original bytes in the backup if this page is replaced. */ }
        if (text === previous) continue;
      }
      inventory.add(slot);
      prospective.set(path, bytes);
      changes.push({ slot, path, before, text, bytes });
    }
    if (setupUsage(prospective) > volumeDataBytes(kib)) {
      throw new Error("The edited setup does not fit the " + kib + " KiB setup drive with its filesystem overhead.");
    }
    await validateEdits(changes.map(({ slot, text }) => [slot, text]), [...inventory]);
    if (!dialog.open) return;
    if (!changes.length) {
      report("The open pages already match " + root.name + ".");
      return;
    }
    preview = { root, drive, changes };
    report("Review the changes for " + root.name + ". Save a backup on your computer before writing.");
  }

  function choose() {
    reset();
    void withControls(async () => {
      try {
        root = await window.showDirectoryPicker({ mode: "readwrite", id: "open-captain-setup" });
      } catch (error) {
        if ((error as Error).name === "AbortError") return;
        throw error;
      }
      await previewApply(root);
    });
  }

  function changeCapacity() {
    const chosen = root;
    if (!chosen || busy) return;
    preview = null;
    void withControls(() => previewApply(chosen));
  }

  async function backUp(drive: Drive, root: FileSystemDirectoryHandle) {
    let backup;
    try {
      backup = await window.showSaveFilePicker({ id: "open-captain-backup",
        suggestedName: "open-captain-before-apply.zip", excludeAcceptAllOption: true,
        types: [{ description: "Open Captain setup backup", accept: { "application/zip": [".zip"] } }] });
    } catch (error) {
      if ((error as Error).name === "AbortError") return false;
      throw error;
    }
    if (!dialog.open) return false;
    if (await root.resolve(backup)) throw new Error("Save the backup outside the selected setup drive.");
    await writeFile(backup, setupArchive(drive.files));
    return true;
  }

  function apply(event: SubmitEvent) {
    if (event.submitter !== confirmButton) return;
    event.preventDefault();
    if (!preview || busy) return;
    const { root, drive, changes } = preview;
    void withControls(async () => {
      if (!await backUp(drive, root)) return;
      const fresh = await readDrive(root);
      if (!dialog.open) return;
      if (!sameDrive(drive, fresh)) {
        preview = null;
        throw new Error("The drive changed after the preview. Choose it again to compare the latest files.");
      }
      let applied = 0;
      try {
        for (const change of changes) {
          if (!dialog.open) return;
          await writePage(fresh, change.slot, fileName(change.slot), change.before, change.bytes);
          const page = editor.pages.get(change.slot);
          if (page && exportText(page.text) === change.text) editor.markSaved(change.slot);
          applied += 1;
        }
      } catch (error) {
        throw new Error(applied + " of " + changes.length + " pages verified. " +
          (error as Error).message + " Reopen the drive to preview the remaining changes.");
      } finally {
        preview = null;
        host.pagesChanged();
      }
      report("Applied " + applied + (applied === 1 ? " page. " : " pages. ") +
        "Eject OPENCP and use the pedal's resume switch to return to play.");
    });
  }
</script>

<dialog bind:this={dialog} class="editor-dialog" id="apply-dialog" aria-labelledby="apply-title"
  oncancel={(event) => { if (busy) event.preventDefault(); }}>
  <h1 id="apply-title">Apply to OPENCP</h1>
  <p>Put the pedal in USB Setup, then choose its <code>OPENCP</code> drive.</p>
  <label hidden={!askCapacity}>Capacity of this older setup drive
    <select bind:value={capacity} disabled={busy} onchange={changeCapacity}>
      <option value="64">64 KiB (RAM trial)</option>
      <option value="512">512 KiB (installed firmware)</option>
    </select>
  </label>
  <p id="apply-status" role="status" data-error={status.error || undefined}>{status.text}</p>
  <ul class="setup-changes" hidden={!preview}>
    {#each preview?.changes ?? [] as { path, before } (path)}
      <li>{before ? "Replace" : "Add"} {path}</li>
    {/each}
  </ul>
  <form method="dialog" class="file-actions setup-actions" aria-labelledby="apply-title" onsubmit={apply}>
    <!-- svelte-ignore a11y_autofocus -->
    <button value="close" disabled={busy} autofocus>Close</button>
    <button bind:this={chooseButton} type="button" disabled={busy} onclick={choose}>Choose OPENCP drive</button>
    <button bind:this={confirmButton} class="primary" value="apply" disabled={busy} hidden={!preview}>Back up and apply</button>
  </form>
</dialog>
