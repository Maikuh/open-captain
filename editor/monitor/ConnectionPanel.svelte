<script lang="ts">
  import { portName } from "../lib/midi-messages.ts";
  import type { MidiConnection } from "./midi-connection.svelte.ts";

  interface Props {
    connection: MidiConnection;
    onoutputchange: () => void;
    ondisconnect: () => void;
  }

  let { connection, onoutputchange, ondisconnect }: Props = $props();
  let includeSysEx = $state(false);
  let connectButton: HTMLButtonElement;

  const placeholder = (type: string, count: number) =>
    count || !connection.access ? "Select an " + type : "No MIDI " + type + "s";

  function disconnect() {
    connection.disconnect();
    ondisconnect();
    connectButton.focus();
  }
</script>

<section class="connection" aria-labelledby="connection-title">
  <div class="section-heading">
    <h2 id="connection-title">Connection</h2>
    <div class="actions">
      <label class="check">
        <input type="checkbox" bind:checked={includeSysEx} disabled={!connection.supported || connection.busy}>
        Include SysEx
      </label>
      <button type="button" class="primary" bind:this={connectButton}
        disabled={!connection.supported || connection.busy} onclick={() => connection.connect(includeSysEx)}>
        {connection.access ? "Reconnect MIDI" : "Connect MIDI"}
      </button>
      {#if connection.access}
        <button type="button" disabled={connection.busy} onclick={disconnect}>Disconnect</button>
      {/if}
    </div>
  </div>
  <p role="status" data-error={connection.status.error || undefined}>{connection.status.text}</p>
  <div class="form-grid ports">
    <div>
      <label for="midi-input">Listen from</label>
      <select id="midi-input" disabled={!connection.inputs.length}
        bind:value={() => connection.inputId, (id) => connection.selectInput(id)}>
        <option value="">{placeholder("input", connection.inputs.length)}</option>
        {#each connection.inputs as port (port.id)}
          <option value={port.id}>{portName(port)}</option>
        {/each}
      </select>
    </div>
    <div>
      <label for="midi-output">Send to</label>
      <select id="midi-output" disabled={!connection.outputs.length}
        bind:value={() => connection.outputId, (id) => { connection.selectOutput(id); onoutputchange(); }}>
        <option value="">{placeholder("output", connection.outputs.length)}</option>
        {#each connection.outputs as port (port.id)}
          <option value={port.id}>{portName(port)}</option>
        {/each}
      </select>
    </div>
  </div>
</section>

<style>
  .connection { border-block: 1px solid var(--border); margin-block: 1.5rem; padding-block: 1rem; }
  .section-heading { margin-bottom: .15rem; }
  .ports { margin: .75rem 0 0; }
  .actions { display: flex; gap: .5rem; align-items: center; flex-wrap: wrap; }
  .check { display: inline-flex; gap: .45rem; align-items: center; }
</style>
