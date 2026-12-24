<script lang="ts">
  import { onDestroy } from "svelte";
  import VirtualSwitches from "../components/VirtualSwitches.svelte";
  import { portName } from "../lib/midi-messages.ts";
  import type { EditorState } from "./editor-state.svelte.ts";
  import { LiveSession, type LiveGesture } from "./live-session.svelte.ts";

  interface Props {
    editor: EditorState;
    /** Shows a switch pressed on the pedal, on its page when that page is open. */
    onfollow: (key: string, page: number) => void;
  }

  let { editor, onfollow }: Props = $props();
  let follow = $state(true);
  let gesture = $state<LiveGesture>("tap");
  const session = new LiveSession((key, page) => { if (follow) onfollow(key, page); });
  const { connection } = session;

  const pedal = $derived(session.pedal);
  const ports = $derived([
    { label: "Pedal input", id: connection.inputId, list: connection.inputs, select: (id: string) => session.selectInput(id) },
    { label: "Pedal output", id: connection.outputId, list: connection.outputs, select: (id: string) => session.selectOutput(id) },
  ]);

  onDestroy(() => session.disconnect());
</script>

<details class="validation" id="live-mode">
  <summary>Live mode</summary>
  <p class="hint">Mirror the switches and rings of a pedal connected over USB, and press its switches from here. The pedal plays its own installed pages, so apply your edits to try them.</p>
  <div class="file-actions">
    {#if connection.access}
      <button type="button" onclick={() => session.disconnect()}>Disconnect</button>
    {:else}
      <button type="button" disabled={connection.busy} onclick={() => session.connect()}>Connect pedal</button>
    {/if}
    {#if connection.access}
      {#each ports as { label, id, list, select } (label)}
        <label>{label}
          <select value={id} onchange={(event) => select(event.currentTarget.value)}>
            <option value="">Select a port</option>
            {#each list as port (port.id)}<option value={port.id}>{portName(port)}</option>{/each}
          </select>
        </label>
      {/each}
    {/if}
  </div>
  <p role="status" data-error={session.status.error || undefined}>{session.status.text}</p>
  {#if pedal}
    <p>Page on the pedal: {editor.pages.has(pedal.page) ? editor.pageLabel(pedal.page) : "page" + pedal.page + ".txt (not open here)"}</p>
    <div class="file-actions">
      <label>Click sends
        <select bind:value={gesture} disabled={!pedal.controlChannel}>
          <option value="tap">Press and release</option>
          <option value="hold">Hold and long release</option>
          <option value="double">Double press</option>
        </select>
      </label>
      <label><input type="checkbox" bind:checked={follow}> Select switches pressed on the pedal</label>
    </div>
    <VirtualSwitches model={editor.model} label="Pedal footswitches" held={pedal.held} colors={(index) => session.rings[index]}
      disabled={!pedal.controlChannel} onpress={(index) => session.send(index, gesture)} />
    {#if !pedal.controlChannel}
      <p class="hint">Turn on External control on the pedal's page to press its switches from here.</p>
    {/if}
  {/if}
</details>
