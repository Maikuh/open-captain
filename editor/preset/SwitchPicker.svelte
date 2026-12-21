<script lang="ts">
  import { flushSync } from "svelte";
  import { captainModels } from "../lib/models.ts";
  import {
    assignmentSummary, colorText, eventCommands, eventName, keyModel, setting, uniformRingColor,
  } from "../lib/page-model.ts";
  import type { EditorState } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
    monitorUrl: string;
    onselect: (key: string) => void;
  }

  let { editor, monitorUrl, onselect }: Props = $props();
  let picker: HTMLElement;

  const faceRows = [captainModels.keyOrder.slice(0, 5), captainModels.keyOrder.slice(5)];
  const tapEvents: Record<string, string> = { short_dw: "1", long: "2", short_up: "3", long_up: "4", double: "5" };

  const showFace = $derived(editor.model.id === "10s");
  const switches = $derived(new Map(editor.model.keys.map((key) => {
    const summary = assignmentSummary(editor.page, key);
    const label = "Switch " + captainModels.label(editor.model, key) + (summary ? ", " + summary : "");
    const glow = uniformRingColor(keyModel(editor.page, key).colors.get(1)?.value ?? "");
    return [key, { summary, label, glow: glow && glow !== "000000" ? "#" + glow : null }];
  })));

  const testLink = $derived.by(() => {
    const { page, selectedKey: key, currentStep: step } = editor;
    const tapMode = keyModel(page, key).ledMode === "tap";
    const assigned = (name: string) => eventCommands(page, key, name) || eventName(page, key, name);
    const tapRelease = !assigned("short_dw" + step) && assigned("short_up" + step);
    const params = new URLSearchParams({
      model: editor.model.id, switch: key, mode: tapMode ? "tempo" : "led",
      event: tapMode ? (tapRelease ? "3" : "1") : tapEvents[editor.gesture],
      channel: setting(page, "externalmidicontrolch", "16"),
    });
    const color = uniformRingColor(colorText(page, key, step) || colorText(page, key, 0));
    if (color) params.set("color", color);
    return monitorUrl + "#" + params;
  });

  const warning = $derived.by(() => {
    const keys = captainModels.unavailableKeys(editor.model, editor.page.sections).map(({ key }) => "[key" + key + "]");
    return keys.length ? editor.model.name + " cannot use " + keys.join(", ") + "." : "";
  });

  /** Moves focus to the selected switch, after pending state changes render. */
  export function focusSelected() {
    flushSync();
    picker.querySelector<HTMLElement>('[aria-pressed="true"]')?.focus();
  }
</script>

<div class="section-heading">
  <h2 id="switch-title">Footswitches</h2>
  <div class="switch-tools">
    <span class="switch-focus">Switch {editor.selectedLabel}</span>
    <a href={testLink} target="_blank" rel="noopener">Test switch</a>
  </div>
</div>
{#if warning}<p class="hint model-warning" role="status">{warning}</p>{/if}
<div bind:this={picker}>
  {#if showFace}
    <div class="captain-face switch-face" role="group" aria-label="Pick a footswitch">
      <div class="captain-face-mark" aria-hidden="true">OPEN<br>CAPTAIN</div>
      <div class="captain-face-display" aria-hidden="true">
        <span>{setting(editor.page, "page_name", "MIDI") || "Page " + editor.activeSlot}</span>
        <strong>{String(editor.activeSlot).padStart(2, "0")}</strong>
        <b>{switches.get(editor.selectedKey)?.summary || "—"}</b>
        <span>SWITCH {editor.selectedKey}</span>
      </div>
      <div class="captain-face-knob" aria-hidden="true"></div>
      <div class="captain-face-slot" aria-hidden="true"></div>
      {#each faceRows as row (row)}
        <div class="captain-face-row">
          {#each row as key (key)}
            {@const view = switches.get(key)!}
            <button type="button" class="captain-face-switch" class:is-lit={view.summary}
              style:--captain-face-glow={view.glow} aria-label={view.label}
              aria-pressed={key === editor.selectedKey} title={view.summary || "Not set up"} onclick={() => onselect(key)}>
              <span class="captain-face-ring"></span>
              <span class="captain-face-label">{key}</span>
            </button>
          {/each}
        </div>
      {/each}
    </div>
  {:else}
    <div class="switches" role="group" aria-label="Pick a footswitch"
      style:--switch-columns={editor.model.rows[0].length} data-vertical={editor.model.segmented || undefined}>
      {#each editor.model.keys as key (key)}
        {@const view = switches.get(key)!}
        <button type="button" class="footswitch" aria-label={view.label}
          aria-pressed={key === editor.selectedKey} onclick={() => onselect(key)}>
          <span>{captainModels.label(editor.model, key)}</span>
          <small>{view.summary}</small>
        </button>
      {/each}
    </div>
  {/if}
</div>

<style>
  .switch-focus { color: var(--muted); font-size: .85rem; }
</style>
