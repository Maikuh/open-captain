<script lang="ts">
  import { commandText, isOn, setting } from "../lib/page-model.ts";
  import type { EditorState } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
    /** The [GlobalSetup] setting this field edits. */
    name: string;
    label: string;
    /** `commands` edits a command list; the others a single bracketed value. */
    kind?: "text" | "number" | "select" | "checkbox" | "commands";
    /** What the firmware uses when the page leaves the setting out. */
    fallback?: string;
    options?: [string, string][];
    min?: number;
    max?: number;
    maxlength?: number;
    pattern?: string;
    /** Message for a typed value the firmware would not take as is, or "". */
    check?: (value: string) => string;
    onset: (name: string, value: string, list?: boolean) => void;
  }

  let { editor, name, label, kind = "text", fallback = "", options = [], min, max, maxlength, pattern, check, onset }: Props = $props();

  const stored = $derived(kind === "commands" ? commandText(editor.page.expression.get(name)) : setting(editor.page, name, fallback));
  let text = $derived(stored);
  let number = $derived(Number(stored));
  let checked = $derived(isOn(stored));

  let textField = $state<HTMLInputElement>();
  // A value already in the page stays valid, so it cannot block a download.
  $effect(() => textField?.setCustomValidity(text === stored ? "" : check?.(text) ?? ""));

  function commit(input: HTMLInputElement | HTMLSelectElement) {
    if (!input.reportValidity()) return;
    if (kind === "commands") onset(name, input.value.trim(), true);
    else onset(name, "[" + (kind === "checkbox" ? (checked ? "on" : "off") : input.value.trim()) + "]");
  }
</script>

{#if kind === "checkbox"}
  <label><input type="checkbox" data-setting={name} bind:checked onchange={(event) => commit(event.currentTarget)}> {label}</label>
{:else if kind === "select"}
  <label><span id="{name}-label">{label}</span>
    <select aria-labelledby="{name}-label" data-setting={name} bind:value={text} onchange={(event) => commit(event.currentTarget)} required>
      {#each options as [value, optionLabel] (value)}<option {value}>{optionLabel}</option>{/each}
    </select>
  </label>
{:else if kind === "number"}
  <label>{label}
    <input type="number" data-setting={name} bind:value={number} onchange={(event) => commit(event.currentTarget)}
      {min} {max} step="1" required>
  </label>
{:else}
  <label>{label}
    <input bind:this={textField} data-setting={kind === "commands" ? undefined : name} bind:value={text} onchange={(event) => commit(event.currentTarget)}
      {maxlength} {pattern} required={kind === "text"} spellcheck="false">
  </label>
{/if}
