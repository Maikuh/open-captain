<script lang="ts">
  import { flushSync } from "svelte";
  import type { EditHistory } from "./edit-history.svelte.ts";
  import type { EditorState } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
    history: EditHistory<unknown>;
    oncreate: (starter: boolean) => void;
    onopen: (files: File[]) => void;
    ondownload: () => void;
    ondownloadall: () => void;
    onrestore: (redo: boolean) => void;
    onselect: (slot: number) => void;
    onclose: () => void;
    onopensetup: () => void;
    onapply: () => void;
    oninstall: () => void;
    /** Saves this tab's drafts over the ones another tab saved. */
    onkeep: () => void;
    /** Applying writes to the drive through the File System Access API. */
    canApply: boolean;
  }

  let { editor, history, oncreate, onopen, ondownload, ondownloadall, onrestore, onselect, onclose,
    onopensetup, onapply, oninstall, onkeep, canApply }: Props = $props();
  let fileInput: HTMLInputElement;
  let undoButton: HTMLButtonElement;
  let redoButton: HTMLButtonElement;

  function openFiles() {
    const files = Array.from(fileInput.files ?? []);
    fileInput.value = "";
    if (files.length) onopen(files);
  }

  function restore(redo: boolean) {
    onrestore(redo);
    flushSync();
    // Keep keyboard focus in the toolbar when the pressed button runs out of history.
    const [pressed, other] = redo ? [redoButton, undoButton] : [undoButton, redoButton];
    if (document.activeElement === pressed && pressed.disabled) other.focus();
  }
</script>

<div class="file-actions editor-actions">
  <button type="button" disabled={editor.busy} onclick={() => oncreate(false)}>New page</button>
  <button type="button" disabled={editor.busy} onclick={() => oncreate(true)}>New starter preset</button>
  <button type="button" disabled={editor.busy} onclick={() => fileInput.click()}>Open pages</button>
  <input bind:this={fileInput} type="file" accept=".txt,text/plain" multiple hidden onchange={openFiles}>
  <button type="button" disabled={editor.busy} onclick={onopensetup}>Open setup</button>
  <button type="button" disabled={editor.busy} hidden={!canApply} onclick={onapply}>Apply to OPENCP</button>
  <button type="button" onclick={oninstall}>Install firmware</button>
  <button class="primary" type="button" disabled={editor.busy} onclick={ondownload}>Download page</button>
  <button type="button" disabled={editor.busy} onclick={ondownloadall}>Download all (.zip)</button>
  <button bind:this={undoButton} type="button" disabled={editor.busy || !history.canUndo} onclick={() => restore(false)}>Undo</button>
  <button bind:this={redoButton} type="button" disabled={editor.busy || !history.canRedo} onclick={() => restore(true)}>Redo</button>
</div>
<div class="page-nav">
  <label for="page-picker">Current page</label>
  <select id="page-picker" disabled={editor.busy}
    bind:value={() => editor.activeSlot, (slot) => onselect(Number(slot))}>
    {#each editor.pageNumbers as slot (slot)}
      <option value={slot}>{editor.pageLabel(slot) + (editor.isDirty(slot) ? " (unsaved)" : "")}</option>
    {/each}
  </select>
  <button type="button" disabled={editor.busy} onclick={onclose}>Close page</button>
  <p id="status" role="status" data-error={editor.status.error || undefined}>{editor.status.text}</p>
</div>
<p id="draft-status" class="hint" role="status" hidden={!editor.draftStatus}>{editor.draftStatus}</p>
{#if editor.draftConflict}
  <div class="file-actions" role="group" aria-label="Choose a draft version">
    <button type="button" onclick={onkeep}>Keep this tab's version</button>
    <button type="button" onclick={() => window.location.reload()}>Load the other version</button>
  </div>
{/if}
