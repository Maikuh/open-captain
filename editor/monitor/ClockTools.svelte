<script lang="ts">
  import type { ClockInput, ClockOutput } from "./midi-clock.svelte.ts";
  import type { MidiConnection } from "./midi-connection.svelte.ts";

  interface Props {
    connection: MidiConnection;
    clockInput: ClockInput;
    clockOutput: ClockOutput;
  }

  let { connection, clockInput, clockOutput }: Props = $props();
  let bpm = $state<number | null>(120);
  let bpmField: HTMLInputElement;

  const startDisabled = $derived(!connection.output || clockOutput.opening);

  function start(transport: 0xfa | 0xfb) {
    if (bpmField.reportValidity()) void clockOutput.start(transport, bpm!);
  }

  function changeBpm() {
    if (bpmField.checkValidity()) clockOutput.setBpm(bpm!);
  }
</script>

<section class="clock-tools" aria-labelledby="clock-tools-title">
  <h2 id="clock-tools-title">MIDI Clock</h2>
  <p class="hint">{clockInput.text}</p>
  <label>Outgoing BPM
    <input bind:this={bpmField} bind:value={bpm} onchange={changeBpm} type="number" min="20" max="500" required>
  </label>
  <div class="actions">
    <button type="button" disabled={startDisabled} onclick={() => start(0xfa)}>Start</button>
    <button type="button" disabled={startDisabled} onclick={() => start(0xfb)}>Continue</button>
    <button type="button" disabled={!clockOutput.running} onclick={() => clockOutput.stop()}>Stop</button>
  </div>
  <p class="output-status" role="status" data-error={clockOutput.status.error || undefined}>{clockOutput.status.text}</p>
</section>

<style>
  .clock-tools { border-block-start: 1px solid var(--border); margin-block-start: 1rem; padding-block-start: 1rem; }
  .actions { display: flex; gap: .5rem; align-items: center; flex-wrap: wrap; margin-block-start: .65rem; }
  .output-status:empty { margin: 0; }
</style>
