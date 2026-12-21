<script lang="ts">
  import { flushSync } from "svelte";
  import { portName } from "../lib/midi-messages.ts";
  import { eventCommands, gestureLabels } from "../lib/page-model.ts";
  import type { EditorState } from "./editor-state.svelte.ts";
  import { LearnSession, maxLearnMessages } from "./learn-session.svelte.ts";

  interface Props {
    editor: EditorState;
    /** Writes the commands; returns an error to show instead of closing. */
    onapply: (commands: string, replace: boolean) => string | null;
  }

  let { editor, onapply }: Props = $props();
  let dialog: HTMLDialogElement;
  let listenButton: HTMLButtonElement;
  let cancelButton: HTMLButtonElement;
  let messageList = $state<HTMLOListElement>();
  let session = $state.raw<LearnSession | null>(null);
  let target = $state("");

  let recording = $derived(Boolean(session?.capture));
  let available = $derived(Boolean(session?.access) && !session?.connecting);
  let count = $derived(session?.messages.length ?? 0);
  let review = $derived(!recording && count > 0);

  export function show() {
    session?.release();
    const current: LearnSession = new LearnSession(eventCommands(editor.page, editor.selectedKey, editor.actionSetting), {
      active: () => dialog.open && session === current,
      onfull: () => {
        if (document.activeElement !== listenButton) return;
        flushSync();
        messageList?.querySelector("button")?.focus();
      },
    });
    session = current;
    target = [editor.pageLabel(editor.activeSlot), "Switch " + editor.selectedLabel,
      gestureLabels[editor.gesture], "Step " + editor.currentStep].join(" · ");
    dialog.showModal();
    if (window.isSecureContext && typeof navigator.requestMIDIAccess === "function") void current.connect();
    else current.report("Web MIDI is unavailable here. Open the editor directly in Chrome or Edge, or enter commands manually.", true);
  }

  function remove(index: number) {
    session!.remove(index);
    flushSync();
    const rows = messageList?.querySelectorAll("button") ?? [];
    (rows[Math.min(index, rows.length - 1)] ?? (listenButton.disabled ? cancelButton : listenButton)).focus();
  }

  function apply(replace: boolean) {
    if (!session || recording || !count) return;
    const error = onapply(session.commands(replace), replace);
    if (error) session.report(error, true);
    else dialog.close();
  }

  function closed() {
    session?.release();
    session = null;
  }
</script>

<dialog bind:this={dialog} class="editor-dialog" id="learn-dialog" aria-labelledby="learn-title" aria-describedby="learn-target"
  onclose={closed}>
  <h1 id="learn-title">Learn MIDI</h1>
  <p id="learn-target">{target}</p>
  <label class="learn-port">MIDI input
    <select disabled={!available || recording || !session?.ports.length}
      bind:value={() => session?.input ?? "", (id) => session?.chooseInput(id)}>
      <option value="">{session?.access && !session.ports.length ? "No MIDI inputs" : "Select a MIDI input"}</option>
      {#each session?.ports ?? [] as port (port.id)}
        <option value={port.id}>{portName(port)}</option>
      {/each}
    </select>
  </label>
  <div class="file-actions learn-actions">
    <button bind:this={listenButton} type="button" onclick={() => session?.toggleCapture()}
      disabled={!available || !session?.input || (!recording && count >= maxLearnMessages)}>
      {recording ? "Stop capture" : count ? "Capture more" : "Start capture"}
    </button>
    <label class="learn-sysex">
      <input type="checkbox" disabled={!available || recording}
        bind:checked={() => session?.includeSysEx ?? false, (checked) => session?.setSysEx(checked)}>
      Include SysEx
    </label>
    <button type="button" hidden={!session?.retry} onclick={() => session?.connect()}>Retry MIDI access</button>
  </div>
  <p id="learn-status" role="status" data-error={session?.status.error || undefined}>{session?.status.text}</p>
  <p class="hint" hidden={!recording && !count && !session?.skippedSysEx}>{session?.countText}</p>
  <section aria-labelledby="learn-preview-title" hidden={!review}>
    <h2 id="learn-preview-title">Captured messages</h2>
    <ol bind:this={messageList} class="learn-messages">
      {#each session?.messages ?? [] as { description, hex }, index (index)}
        <li>
          <div class="learn-message-row">
            <div>{description}<code>{hex}</code></div>
            <button type="button" aria-label={"Remove message " + (index + 1)} onclick={() => remove(index)}>Remove</button>
          </div>
        </li>
      {/each}
    </ol>
    <p hidden={!session?.existing}>Current commands <code>{session?.existing}</code></p>
  </section>
  <form method="dialog" class="file-actions learn-footer">
    <!-- svelte-ignore a11y_autofocus -->
    <button bind:this={cancelButton} type="submit" autofocus>Cancel</button>
    <button type="button" hidden={!review || !session?.existing} onclick={() => apply(true)}>Replace commands</button>
    <button class="primary" type="button" disabled={!review} onclick={() => apply(false)}>Append sequence</button>
  </form>
</dialog>
