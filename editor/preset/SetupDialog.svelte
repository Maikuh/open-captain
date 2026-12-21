<script lang="ts">
  import { onMount } from "svelte";
  import { capacityWarning, folderEntries, planRestore, readSetup, setupArchive, setupCapacity, driveCapacity, type RestorePlan,
    type SetupEntry, type SetupFiles } from "../lib/setup-files.ts";
  import { readZipDirectory } from "../lib/zip.ts";
  import type { EditorState, Status } from "./editor-state.svelte.ts";
  import type { SetupHost, SetupState } from "./setup-state.svelte.ts";

  interface Props {
    editor: EditorState;
    setup: SetupState;
    host: SetupHost;
  }

  let { editor, setup, host }: Props = $props();
  let dialog: HTMLDialogElement;
  let folderInput: HTMLInputElement;
  let zipInput: HTMLInputElement;
  let restoreInput: HTMLInputElement;
  let folderPicker = $state(true);
  let status = $state<Status>({ text: "" });
  let busy = $state(false);
  let restore = $state.raw<(RestorePlan & { destination: SetupFiles; name: string }) | null>(null);
  let session = 0;

  let loaded = $derived(setup.loaded);
  let instructions = $derived.by(() => {
    if (!restore?.changes.length) return "This setup already matches.";
    const removals = restore.changes.some(({ action }) => action === "Remove");
    return ["Back up the destination before applying these changes.",
      removals ? "Remove the listed files from OPENCP." : "",
      restore.writes.size ? "Extract the restore ZIP and copy its files into their matching locations on OPENCP." : "",
    ].filter(Boolean).join(" ");
  });

  onMount(() => {
    folderPicker = "webkitdirectory" in folderInput;
  });

  function report(text: string, error = false) {
    status = { text, error };
  }

  export function show() {
    session += 1;
    restore = null;
    report(busy ? "Waiting for the previous file read…" : folderPicker ? "" :
      "This browser can open backups as ZIP files. Use a browser with folder selection to compare a drive.");
    dialog.showModal();
  }

  // A read that finishes after the dialog closed or reopened must not touch the new session.
  async function withControls(work: (stillOpen: () => boolean) => Promise<void>) {
    if (busy) return;
    const started = session;
    const stillOpen = () => dialog.open && started === session;
    busy = true;
    report("Reading setup files…");
    try {
      await work(stillOpen);
    } catch (error) {
      if (stillOpen()) report((error as Error).message, true);
    } finally {
      busy = false;
      if (dialog.open && started !== session) report("");
    }
  }

  function open(files: SetupFiles, name: string, capacity = 0) {
    const dirty = editor.pageNumbers.some((slot) => editor.isDirty(slot));
    if (dirty && !window.confirm("Replace the open pages and discard their unsaved edits?")) {
      report("Kept the open pages.");
      return;
    }
    restore = null;
    const result = setup.open(files, name, capacity);
    report(result.text, result.error);
  }

  function takeFiles(input: HTMLInputElement) {
    const files = Array.from(input.files ?? []);
    input.value = "";
    return files;
  }

  function openFolder() {
    const entries = folderEntries(takeFiles(folderInput));
    if (!entries.length) return;
    void withControls(async (stillOpen) => {
      const [files, capacity] = await Promise.all([readSetup(entries), setupCapacity(entries)]);
      if (stillOpen()) open(files, folderName(entries), capacity);
    });
  }

  function openZip() {
    const [file] = takeFiles(zipInput);
    if (!file) return;
    void withControls(async (stillOpen) => {
      if (file.size > 4 * driveCapacity) throw new Error("Choose an Open Captain setup ZIP up to 2 MiB.");
      const files = await readSetup(readZipDirectory(await file.arrayBuffer()));
      if (stillOpen()) open(files, file.name);
    });
  }

  function compare() {
    const entries = folderEntries(takeFiles(restoreInput));
    if (!entries.length) return;
    restore = null;
    void withControls(async (stillOpen) => {
      const [destination, desired, capacity] =
        await Promise.all([readSetup(entries), setup.edited(), setupCapacity(entries)]);
      if (!stillOpen()) return;
      restore = { ...planRestore(destination, desired), destination, name: folderName(entries) };
      const warning = capacityWarning(desired, capacity);
      report("Compared setup files by content." + (warning && " " + warning), Boolean(warning));
    });
  }

  function folderName(entries: SetupEntry[]) {
    return entries[0].name.split("/")[0];
  }

  function download(name: string, files: SetupFiles, message: string) {
    host.downloadFile(name, setupArchive(files));
    report(message);
  }

  function downloadEdited() {
    void withControls(async (stillOpen) => {
      const files = await setup.edited();
      if (!stillOpen()) return;
      host.downloadFile("open-captain-edited-backup.zip", setupArchive(files));
      setup.markEditedSaved();
      const warning = capacityWarning(files, setup.loaded?.stored.capacity ?? 0);
      report("Downloaded the edited setup backup." + (warning && " " + warning), Boolean(warning));
    });
  }
</script>

<dialog bind:this={dialog} class="editor-dialog" id="setup-dialog" aria-labelledby="setup-title" aria-busy={busy || undefined}>
  <h1 id="setup-title">Open setup</h1>
  <p>Choose the <code>OPENCP</code> drive, a copy of its setup folder, or a setup backup ZIP.</p>
  <div class="file-actions setup-actions">
    <button type="button" disabled={busy} hidden={!folderPicker} onclick={() => folderInput.click()}>Choose setup folder</button>
    <button type="button" disabled={busy} onclick={() => zipInput.click()}>Choose backup ZIP</button>
    <input bind:this={folderInput} type="file" webkitdirectory multiple hidden onchange={openFolder}>
    <input bind:this={zipInput} type="file" accept=".zip,application/zip" hidden onchange={openZip}>
    <input bind:this={restoreInput} type="file" webkitdirectory multiple hidden onchange={compare}>
  </div>
  <p id="setup-status" role="status" data-error={status.error || undefined}>{status.text}</p>
  {#if loaded}
    <section aria-labelledby="setup-loaded-title">
      <h2 id="setup-loaded-title">Current setup</h2>
      <p>{loaded.stored.name} · {loaded.files.size - 1} setup files</p>
      <div class="file-actions setup-actions">
        <button type="button" disabled={busy}
          onclick={() => download("open-captain-backup.zip", loaded.files, "Downloaded the original setup backup.")}>
          Download original backup
        </button>
        <button type="button" disabled={busy} onclick={downloadEdited}>Download edited backup</button>
        <button type="button" disabled={busy} hidden={!folderPicker} onclick={() => restoreInput.click()}>
          Compare restore destination
        </button>
      </div>
      <p class="hint">Restoring includes edits to open pages. Select the destination's <code>OPENCP</code> drive to preview changes.</p>
    </section>
  {/if}
  {#if restore}
    {@const plan = restore}
    <section aria-labelledby="setup-preview-title">
      <h2 id="setup-preview-title">Restore preview</h2>
      <p>{plan.name} · {plan.unchanged} unchanged</p>
      <ul class="setup-changes">
        {#each plan.changes as { path, action } (path)}
          <li data-removal={action === "Remove" || undefined}>{action} {path}</li>
        {/each}
      </ul>
      <p>{instructions}</p>
      <div class="file-actions setup-actions">
        <button type="button" disabled={busy}
          onclick={() => download("open-captain-destination-backup.zip", plan.destination, "Downloaded the destination backup.")}>
          Back up destination
        </button>
        <button class="primary" type="button" disabled={busy} hidden={!plan.writes.size}
          onclick={() => download("open-captain-restore.zip", plan.writes,
            "Downloaded the restore files. Use the preview to apply them to OPENCP.")}>
          Download restore files
        </button>
      </div>
    </section>
  {/if}
  <form method="dialog" class="setup-close">
    <!-- svelte-ignore a11y_autofocus -->
    <button autofocus>Close</button>
  </form>
</dialog>
