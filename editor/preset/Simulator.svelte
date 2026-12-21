<script lang="ts">
  import { onDestroy } from "svelte";
  import { describeMidi, hexBytes } from "../lib/midi-messages.ts";
  import { captainModels, type DeviceModel } from "../lib/models.ts";
  import { captainValidator, type Simulation, type SimulationView } from "../lib/validator.ts";
  import type { EditorState } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
  }

  let { editor }: Props = $props();
  const logLimit = 40;
  let panel: HTMLDetailsElement;
  let feedbackInput = $state<HTMLInputElement>()!;
  let running = $state(false);
  let status = $state("");
  let gesture = $state("0");
  let feedback = $state("");
  let model = $state.raw<DeviceModel | null>(null);
  let view = $state.raw<SimulationView | null>(null);
  let log = $state<string[]>([]);
  let simulation: Simulation | undefined;
  let frame: number | undefined;
  let advancedAt = 0;

  let switches = $derived((model?.keys ?? []).map((key) => ({ key, index: captainModels.keyOrder.indexOf(key) })));
  let label = $derived.by(() => {
    if (!view || !model) return "";
    const { action, program, slot, bpm, menu, pageError, group, offset } = view;
    if (pageError) return "Page unavailable";
    if (menu) return "Menu";
    if (model.segmented) {
      if (bpm) return String(bpm);
      return program === null ? "P" + String(slot).padStart(2, "0") : String(program).padStart(3, "0");
    }
    if (program === null) return action;
    return group ? Math.floor(program / group) + offset + String.fromCharCode(65 + program % group) :
      String(program + offset).padStart(3, "0");
  });
  let caption = $derived(!view || model?.segmented ? "" :
    [view.program === null ? "" : view.action, view.midi, view.bpm ? view.bpm + " BPM" : ""].filter(Boolean).join(" · "));

  function ringColors(index: number) {
    return [0, 1, 2].map((led) => "#" + (view?.leds[index * 3 + led] ?? 0).toString(16).padStart(6, "0"));
  }

  function advance(at: number) {
    frame = undefined;
    if (!panel.open || !simulation) return;
    const elapsed = Math.floor(at - advancedAt);
    if (elapsed > 0) {
      advancedAt += elapsed;
      simulation.advance(elapsed);
    }
    frame = requestAnimationFrame(advance);
  }

  function resume() {
    if (!simulation || frame !== undefined) return;
    advancedAt = performance.now();
    frame = requestAnimationFrame(advance);
  }

  function pause() {
    if (frame === undefined) return;
    cancelAnimationFrame(frame);
    frame = undefined;
  }

  onDestroy(pause);

  async function run() {
    running = true;
    try {
      const validate = await captainValidator;
      const preset = editor.pages.get(editor.activeSlot);
      if (!validate || !preset || !validate(preset.text).valid) {
        status = validate ? "Fix errors in the current preset before running it." : "The firmware simulator could not load.";
        return;
      }
      const preview = editor.model;
      const drafts = new Map([...editor.pages].filter(([slot, page]) => slot === editor.activeSlot || !page.placeholder)
        .map(([slot, page]) => [slot, page.text]));
      log = [];
      model = preview;
      const mask = preview.keys.reduce((value, key) => value | (1 << captainModels.keyOrder.indexOf(key)), 0);
      // McMenuControls: encoder, four-switch, tap-and-hold, encoder only.
      const menuControls = preview.encoderOnly ? 3 : preview.segmented ? 2 : preview.menuKey ? 1 : 0;
      const backKey = preview.backKey ? 1 << captainModels.keyOrder.indexOf(preview.backKey) : 0;
      simulation = validate.simulate(editor.activeSlot, drafts, mask, menuControls, (port, bytes) => {
        log.push((port === 0 ? "USB" : "DIN") + " · " + describeMidi(bytes) + " · " + hexBytes(bytes));
        if (log.length > logLimit) log.shift();
      }, (next) => { view = next; }, backKey);
      status = "Running " + preview.name + " from page " + editor.activeSlot + ".";
      resume();
    } finally {
      running = false;
    }
  }

  function press(index: number) {
    simulation?.gesture(index, Number(gesture));
    resume();
  }

  function receive(event: SubmitEvent) {
    event.preventDefault();
    const message = feedback.trim();
    if (!/^(?:b[\da-f]\s+[0-7][\da-f]\s+[0-7][\da-f]|c[\da-f]\s+[0-7][\da-f])$/i.test(message)) {
      feedbackInput.setCustomValidity("Enter one Control Change or Program Change in spaced hexadecimal bytes.");
      feedbackInput.reportValidity();
      return;
    }
    simulation?.receive(Uint8Array.from(message.split(/\s+/), (byte) => Number.parseInt(byte, 16)));
  }
</script>

<details bind:this={panel} class="validation" id="simulator" ontoggle={() => (panel.open ? resume() : pause())}>
  <summary>Preset simulator</summary>
  <p class="hint">Run the open drafts with the firmware’s switch logic. MIDI stays in this preview.</p>
  <div class="file-actions">
    <label>Gesture
      <select bind:value={gesture}>
        <option value="0">Tap (press and release)</option>
        <option value="1">Press</option>
        <option value="2">Hold</option>
        <option value="3">Release</option>
        <option value="4">Double press</option>
      </select>
    </label>
    <button type="button" disabled={running} onclick={run}>Run current drafts</button>
  </div>
  <p role="status">{status}</p>
  {#if model}
    <div class="lcd" id="simulator-display" role="group" aria-label="Simulated display"
      data-theme={view?.theme ? "amber" : "classic"} data-segmented={model.segmented || undefined}>
      <span id="simulator-page">{model.segmented ? "" : view?.name}</span>
      <strong id="simulator-action">{label}</strong>
      <span id="simulator-caption">{caption}</span>
    </div>
    <div class="switches simulator-switches" role="group" aria-label="Virtual footswitches"
      style:--switch-columns={model.rows[0].length} data-vertical={model.segmented || undefined}>
      {#each switches as { key, index } (key)}
        {@const colors = ringColors(index)}
        <button type="button" class="footswitch simulator-switch" onclick={() => press(index)}
          aria-pressed={Boolean((view?.held ?? 0) & (1 << index))}
          title={colors.every((color) => color === "#000000") ? "Ring off" : colors.join(" ")}>
          {captainModels.label(model, key)}
          <span class="simulator-ring" aria-hidden="true">
            {#each colors as color, led (led)}<i style:background-color={color}></i>{/each}
          </span>
        </button>
      {/each}
    </div>
    <form class="file-actions" aria-label="Simulate incoming MIDI" onsubmit={receive}>
      <label>Incoming CC or PC (hex)
        <input bind:this={feedbackInput} bind:value={feedback} type="text" required spellcheck="false"
          aria-describedby="simulator-feedback-help" oninput={() => feedbackInput.setCustomValidity("")}>
      </label>
      <button type="submit">Send to simulator</button>
    </form>
    <p class="hint" id="simulator-feedback-help">Enter spaced hex bytes such as B0 14 40 or C0 03.</p>
    <ul class="message-list" aria-label="Simulated MIDI output">
      {#each log as entry, index (index)}<li>{entry}</li>{/each}
    </ul>
  {/if}
</details>
