<script lang="ts">
  import { nameError, pageLoadCcError, pageSelectCcError } from "../lib/field-errors.ts";
  import DisplayPreview from "./DisplayPreview.svelte";
  import type { EditorState } from "./editor-state.svelte.ts";
  import OptionalCcField from "./OptionalCcField.svelte";
  import SettingField from "./SettingField.svelte";

  interface Props {
    editor: EditorState;
    /** Writes a [GlobalSetup] setting; `list` replaces every earlier line of it. */
    onset: (name: string, value: string, list?: boolean) => void;
    /** Moves the active page to another slot; false when the slot is taken. */
    onmove: (slot: number) => boolean;
  }

  let { editor, onset, onmove }: Props = $props();

  const hasScreen = $derived(!editor.model.segmented);
  const isTenSwitch = $derived(editor.model.id === "10s");
  let slot = $derived(editor.activeSlot);

  const curves: [string, string][] = [["linear", "Linear"], ["slow", "Slower near heel"], ["fast", "Faster near heel"]];

  function moveSlot(input: HTMLInputElement) {
    if (!input.reportValidity() || slot === editor.activeSlot) return;
    if (!onmove(slot)) slot = editor.activeSlot;
  }
</script>

<h2 id="page-title">Page settings</h2>
<div class="form-grid">
  <SettingField {editor} {onset} name="page_name" label="Page name" fallback="MIDI" maxlength={31} check={nameError} pattern={"[^\\[\\]]*"} />
  <label>Page slot
    <input id="page-slot" type="number" min="0" max="99" step="1" required disabled={editor.busy}
      bind:value={slot} onchange={(event) => moveSlot(event.currentTarget)}>
  </label>
</div>
<div class="form-grid">
  {#if hasScreen}
    <SettingField {editor} {onset} kind="select" name="display_theme" label="Theme" fallback="classic"
      options={[["classic", "Classic"], ["amber", "Amber"]]} />
    <SettingField {editor} {onset} kind="select" name="display_mode" label="Center readout" fallback="auto"
      options={[["auto", "Automatic"], ["action", "Action name"], ["program", "Program number"]]} />
    <SettingField {editor} {onset} kind="number" name="screenbright" label="Screen brightness" fallback="80" min={0} max={100} />
  {/if}
  <SettingField {editor} {onset} kind="number" name="ledbright" label="LED brightness" fallback="45" min={0} max={100} />
  <SettingField {editor} {onset} kind="number" name="double_ms" label="Double press window (ms)" fallback="300" min={100} max={1000} />
</div>
<div class="checks">
  <SettingField {editor} {onset} kind="checkbox" name="ledselectlowlight" label="Dim unselected scenes" fallback="on" />
  {#if hasScreen}
    <SettingField {editor} {onset} kind="checkbox" name="display_midi_log" label="MIDI history on the display" fallback="off" />
  {/if}
  {#if isTenSwitch}
    <SettingField {editor} {onset} kind="checkbox" name="display_expression" label="Expression meter" fallback="on" />
    <SettingField {editor} {onset} kind="checkbox" name="display_battery" label="Battery icon" fallback="off" />
    <SettingField {editor} {onset} kind="checkbox" name="debug_power" label="Power readings (debug)" fallback="off" />
  {/if}
</div>
<details>
  <summary>MIDI settings</summary>
  <div class="checks">
    <SettingField {editor} {onset} kind="checkbox" name="externalmidicontrol" label="External control" fallback="off" />
    <SettingField {editor} {onset} kind="checkbox" name="pc_bank_preselect" label="Preselect PC banks" fallback="off" />
  </div>
  <div class="form-grid">
    <SettingField {editor} {onset} kind="select" name="midithrough" label="MIDI thru" fallback="off"
      options={[["off", "Off"], ["on", "USB ↔ DIN"], ["all", "USB ↔ DIN and DIN IN → OUT"]]} />
    <SettingField {editor} {onset} kind="number" name="externalmidicontrolch" label="Control channel" fallback="16" min={1} max={16} />
    <OptionalCcField {editor} {onset} id="page-load-cc" name="page_load_cc" label="Page load CC" placeholder="[1][102][0]"
      describedby="page-load-help" check={pageLoadCcError} />
    <OptionalCcField {editor} {onset} id="page-select-cc" name="page_select_cc" label="Page select CCs" placeholder="[1][64]"
      describedby="page-select-help" check={pageSelectCcError} />
    {#if hasScreen}
      <SettingField {editor} {onset} kind="number" name="display_text_ch" label="Host text channel (0 disables)" fallback="0" min={0} max={16} />
    {/if}
    {#if isTenSwitch}
      <SettingField {editor} {onset} kind="select" name="encoder_press" label="Knob press" fallback="page_picker"
        options={[["page_picker", "Menu"], ["midi", "MIDI toggle"]]} />
    {/if}
  </div>
  <p id="page-load-help" class="hint">Enter [channel][CC][value], or leave blank to disable.</p>
  <p id="page-select-help" class="hint">Enter [channel][first CC] to load page 0 with that CC, page 1 with the next one, and so on.</p>
</details>
{#if isTenSwitch}
  <details>
    <summary>Expression pedals</summary>
    {#each [["1", "1"], ["2", "7"]] as [pedal, cc] (pedal)}
      <fieldset>
        <legend>EXP {pedal}</legend>
        <div class="form-grid">
          <SettingField {editor} {onset} kind="number" name="exp{pedal}_ch" label="Channel" fallback="1" min={1} max={16} />
          <SettingField {editor} {onset} kind="number" name="exp{pedal}_cc" label="CC" fallback={cc} min={0} max={127} />
          <SettingField {editor} {onset} kind="number" name="exp{pedal}_min" label="Heel CC value" fallback="0" min={0} max={127} />
          <SettingField {editor} {onset} kind="number" name="exp{pedal}_max" label="Toe CC value" fallback="127" min={0} max={127} />
          <SettingField {editor} {onset} kind="select" name="exp{pedal}_curve" label="Response curve" fallback="linear" options={curves} />
          <SettingField {editor} {onset} kind="checkbox" name="exp{pedal}_pickup" label="Pickup" fallback="off" />
          <SettingField {editor} {onset} kind="commands" name="exp{pedal}_heel" label="Heel commands" />
          <SettingField {editor} {onset} kind="commands" name="exp{pedal}_toe" label="Toe commands" />
        </div>
      </fieldset>
    {/each}
  </details>
{/if}
<DisplayPreview {editor} />
