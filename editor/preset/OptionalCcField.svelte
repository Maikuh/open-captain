<script lang="ts">
  import { setting } from "../lib/page-model.ts";
  import type { EditorState } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
    id: string;
    /** The [GlobalSetup] setting this field edits. Blank stands for [off]. */
    name: string;
    label: string;
    placeholder: string;
    describedby: string;
    check: (value: string) => string;
    onset: (name: string, value: string) => void;
  }

  let { editor, id, name, label, placeholder, describedby, check, onset }: Props = $props();
  const stored = $derived(setting(editor.page, name, "[off]"));
  let text = $derived(stored === "[off]" ? "" : stored);
  let field: HTMLInputElement;

  $effect(() => field.setCustomValidity(check(text)));

  function commit() {
    if (field.reportValidity()) onset(name, text.trim() || "[off]");
  }
</script>

<label>{label}
  <input bind:this={field} {id} type="text" spellcheck="false" {placeholder} aria-describedby={describedby}
    bind:value={text} onchange={commit}>
</label>
