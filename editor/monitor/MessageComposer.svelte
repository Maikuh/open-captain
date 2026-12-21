<script lang="ts">
  import { captainModels, type DeviceModel } from "../lib/models.ts";
  import { portName } from "../lib/midi-messages.ts";
  import type { ActivityLog } from "./activity-log.svelte.ts";
  import { messageKinds, type MessageDraft } from "./message-draft.svelte.ts";
  import type { MidiConnection } from "./midi-connection.svelte.ts";

  interface Props {
    draft: MessageDraft;
    connection: MidiConnection;
    log: ActivityLog;
    model: DeviceModel;
  }

  let { draft, connection, log, model }: Props = $props();
  let sending = $state(false);
  let hexField = $state<HTMLTextAreaElement>();
  let turnOffButton = $state<HTMLButtonElement>();

  const events = [["1", "Press"], ["2", "Hold"], ["3", "Short release"], ["4", "Long release"], ["5", "Double press"]];
  const sysExBlocked = $derived(draft.needsSysEx && !connection.sysexEnabled);
  const sendDisabled = $derived(sending || !connection.output || sysExBlocked);
  const help = $derived(!connection.output ? "Select a MIDI output to send." :
    sysExBlocked ? "Select Include SysEx and reconnect to unlock this message." : "");
  const sendLabel = $derived(draft.kind === "tempo" ? "Send two taps" : draft.kind === "led" ? "Send color" :
    draft.kind === "diagnostics" ? "Request diagnostics" : "Send");
  const usesChannel = $derived(draft.kind === "cc" || draft.kind === "pc");
  const switchEvent = $derived(draft.kind === "switch" || draft.kind === "tempo");

  $effect(() => hexField?.setCustomValidity(draft.hexError));

  async function send(event: SubmitEvent) {
    event.preventDefault();
    if (sendDisabled) return;
    let bytes: Uint8Array, interval: number;
    try {
      bytes = new Uint8Array(draft.compose(event.submitter === turnOffButton));
      interval = draft.tapInterval();
    } catch (error) {
      const message = (error as Error).message;
      draft.status = { text: message, error: true };
      if (draft.kind === "sysex") {
        draft.hexError = message;
        hexField?.setCustomValidity(message);
        hexField?.reportValidity();
      }
      return;
    }

    const output = connection.output!;
    const sendingModel = model;
    const displayText = draft.kind === "display";
    const switchTest = draft.testsSwitch;
    sending = true;
    try {
      if (!await connection.openOutput(output)) {
        draft.status = { text: "The selected output changed. Choose a port and try again.", error: true };
        return;
      }
      if (switchTest && model !== sendingModel) {
        draft.status = { text: "The Captain model changed. Send the test again.", error: true };
        return;
      }
      const start = performance.now();
      output.send(bytes, start);
      log.recordMidi("Sent", output, bytes, start, displayText ? "Host display text" : undefined);
      if (interval) {
        output.send(bytes, start + interval);
        log.recordMidi("Queued", output, bytes, start + interval);
        draft.status = { text: "Queued two taps " + interval + " ms apart. Check BPM on the pedal." };
      } else draft.status = { text: "Sent to " + portName(output) + "." };
    } catch (error) {
      draft.status = { text: "Could not send to " + portName(output) + " (" + (error as Error).name + ").", error: true };
    } finally {
      sending = false;
    }
  }
</script>

<section aria-labelledby="send-title">
  <h2 id="send-title">Send a message</h2>
  <form autocomplete="off" onsubmit={send}>
    <label for="midi-kind">Message</label>
    <select id="midi-kind" bind:value={() => draft.kind, (kind) => draft.setKind(kind)}>
      {#each messageKinds as [value, name] (value)}<option {value}>{name}</option>{/each}
    </select>

    {#if usesChannel}
      <fieldset class="form-grid">
        <legend class="visually-hidden">Channel message</legend>
        <label>Channel <input bind:value={draft.channel} type="number" min="1" max="16" required></label>
        <label>{draft.kind === "cc" ? "CC number" : "Program number"}
          <input bind:value={draft.number} type="number" min="0" max="127" required>
        </label>
        {#if draft.kind === "cc"}
          <label>CC value <input bind:value={draft.value} type="number" min="0" max="127" required></label>
        {/if}
      </fieldset>
    {:else if draft.kind === "display"}
      <fieldset>
        <legend class="visually-hidden">Host display text</legend>
        <label>Host text channel
          <input bind:value={draft.displayChannel} type="number" min="1" max="16" required>
        </label>
        <label>Text
          <input bind:value={draft.displayText} type="text" maxlength="31" spellcheck="false" aria-describedby="midi-display-help">
        </label>
        <p id="midi-display-help" class="hint">Use the active preset’s Host text channel. Send an empty field to clear the text.</p>
      </fieldset>
    {:else if draft.kind === "sysex"}
      <fieldset>
        <legend class="visually-hidden">System Exclusive message</legend>
        <label>Hex bytes
          <textarea bind:this={hexField} bind:value={draft.hex} oninput={() => { draft.hexError = ""; draft.status = { text: "" }; }}
            rows="3" maxlength="512" spellcheck="false" placeholder="F0 7E 7F 06 01 F7" required
            aria-invalid={draft.hexError ? "true" : undefined}
            aria-describedby={draft.hexError ? "midi-hex-help midi-send-status" : "midi-hex-help"}></textarea>
        </label>
        <p id="midi-hex-help" class="hint">Enter one complete message including F0 and F7, up to 64 bytes.</p>
      </fieldset>
    {/if}

    {#if draft.kind === "led" || switchEvent}
      <fieldset class="form-grid">
        <legend class="visually-hidden">Switch to test</legend>
        <div>
          <label for="midi-switch">Footswitch</label>
          <select id="midi-switch" bind:value={draft.footswitch}>
            {#each model.keys as key (key)}<option value={key}>{captainModels.label(model, key)}</option>{/each}
          </select>
        </div>
        {#if switchEvent}
          <label>External control channel
            <input bind:value={draft.controlChannel} type="number" min="1" max="16" required>
          </label>
        {:else}
          <label>Ring color <input bind:value={draft.color} type="color"></label>
        {/if}
      </fieldset>
    {/if}
    {#if draft.kind === "led"}
      <p class="hint led-help">Use external control on the pedal’s active page. Color and off apply to all three LEDs under this switch.</p>
    {/if}
    {#if switchEvent}
      <fieldset class="event-fields">
        <legend class="visually-hidden">Switch gesture settings</legend>
        <label for="midi-event">Gesture</label>
        <select id="midi-event" bind:value={draft.event}>
          {#each events as [value, name] (value)}
            <option {value} disabled={draft.kind === "tempo" && value !== "1" && value !== "3"}>{name}</option>
          {/each}
        </select>
        <p class="hint">Use external control on the pedal’s active page. Watch Activity for any MIDI assigned to this gesture.</p>
      </fieldset>
    {/if}
    {#if draft.kind === "tempo"}
      <fieldset>
        <legend class="visually-hidden">Tap tempo settings</legend>
        <label>Target BPM <input bind:value={draft.bpm} type="number" min="20" max="500" required></label>
        <p class="hint">Sends two taps to the loaded preset. Choose the gesture that tracks tempo for this switch.</p>
      </fieldset>
    {/if}

    <div class="actions">
      <button type="submit" class="primary" disabled={sendDisabled}>{sendLabel}</button>
      {#if draft.kind === "led"}
        <button bind:this={turnOffButton} type="submit" disabled={sendDisabled}>Turn off</button>
      {/if}
    </div>
    {#if help}<p class="hint">{help}</p>{/if}
    <p id="midi-send-status" class="send-status" role="status" data-error={draft.status.error || undefined}>{draft.status.text}</p>
  </form>
</section>

<style>
  fieldset { border: 0; padding: 0; min-inline-size: 0; margin: .8rem 0; }
  .event-fields { margin-bottom: .65rem; }
  .led-help { margin: 0 0 .8rem; }
  input[type="color"] { padding: .2rem; }
  [aria-invalid="true"] { border-color: var(--danger); }
  .actions { display: flex; gap: .5rem; align-items: center; flex-wrap: wrap; }
  .send-status:empty { margin: 0; }
</style>
