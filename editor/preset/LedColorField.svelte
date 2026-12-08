<script lang="ts">
  import { isRingColor, uniformRingColor } from "../lib/page-model.ts";

  interface Props {
    id: string;
    legend: string;
    presetLabel: string;
    label: string;
    placeholder: string;
    /** The committed colors from the page. */
    value: string;
    oncommit: (colors: string) => void;
  }

  let { id, legend, presetLabel, label, placeholder, value, oncommit }: Props = $props();
  let input: HTMLInputElement;
  let text = $derived(value);

  const presets = new Map([
    ["000000", "Off"], ["FFFFFF", "White"], ["FF3030", "Red"], ["FF6600", "Orange"],
    ["FFA000", "Amber"], ["FFE033", "Yellow"], ["38DD72", "Green"], ["36E4FF", "Cyan"],
    ["287BFF", "Blue"], ["A76DFF", "Purple"], ["FF5DAD", "Pink"],
  ]);
  const color = $derived(uniformRingColor(text.trim()));

  $effect(() => {
    void value;
    input.setCustomValidity("");
  });

  function commit() {
    const colors = text.trim();
    input.setCustomValidity(!colors || isRingColor(colors) ? "" : "Use one to three bracketed RGB values, such as [0x287BFF].");
    if (!input.reportValidity()) return;
    if (!colors) text = "[0x000000]";
    oncommit(text.trim());
  }

  function choosePreset(hex: string) {
    if (!hex) {
      input.focus();
      input.select();
      return;
    }
    text = "[0x" + hex + "]";
    commit();
  }
</script>

<fieldset class="led-ring">
  <legend>{legend}</legend>
  <label for="{id}-preset">{presetLabel}
    <span class="led-swatch" aria-hidden="true" style:background-color={color ? "#" + color : null}></span>
  </label>
  <select id="{id}-preset" value={presets.has(color) ? color : ""} onchange={(event) => choosePreset(event.currentTarget.value)}>
    <option value="">Custom hex</option>
    {#each presets as [hex, name] (hex)}<option value={hex}>{name}</option>{/each}
  </select>
  <label>Hex
    <input {id} bind:this={input} bind:value={text} onchange={commit} {placeholder} spellcheck="false" aria-label={label}>
  </label>
</fieldset>
