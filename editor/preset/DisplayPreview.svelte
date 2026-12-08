<script lang="ts">
  import { eventName, isOn, previewProgram, setting } from "../lib/page-model.ts";
  import type { EditorState } from "./editor-state.svelte.ts";

  let { editor }: { editor: EditorState } = $props();

  const name = $derived(setting(editor.page, "page_name", "MIDI") || "Page " + editor.activeSlot);
  const theme = $derived(setting(editor.page, "display_theme", "classic"));
  const program = $derived(previewProgram(editor.page, editor.model));
  const label = $derived(program ?? (editor.model.segmented ? "P" + String(editor.activeSlot).padStart(2, "0") :
    eventName(editor.page, editor.selectedKey, editor.actionSetting)));
  const description = $derived(editor.model.segmented ? "Display " + label :
    name + (label ? ", " + (program === null ? "action name" : "program") + " " + label : "") + ", " + theme + " theme");
  const expression = $derived(editor.model.id === "10s" && isOn(setting(editor.page, "display_expression", "on")));
</script>

<figure class="preview">
  <figcaption>Display preview</figcaption>
  <div class="lcd" role="img" aria-label={description} data-theme={theme} data-segmented={editor.model.segmented || undefined}>
    {#if !editor.model.segmented}<span id="lcd-page" aria-hidden="true">{name}</span>{/if}
    <strong id="lcd-action" aria-hidden="true">{label}</strong>
    {#if expression}<div class="lcd-expression" aria-hidden="true">EXP <span></span></div>{/if}
  </div>
</figure>
