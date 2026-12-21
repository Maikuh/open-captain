<script lang="ts">
  import type { EditorState } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
    oncheck: () => void;
    onjump: (line: number) => void;
  }

  let { editor, oncheck, onjump }: Props = $props();
  const limit = 40;
  let diagnostics = $derived(editor.validation?.diagnostics ?? []);
  let summary = $derived.by(() => {
    if (!editor.validation) return "";
    const warnings = diagnostics.filter((diagnostic) => diagnostic.warning).length;
    const errors = diagnostics.length - warnings;
    const counts = [
      errors ? errors + (errors === 1 ? " error" : " errors") : "",
      warnings ? warnings + (warnings === 1 ? " warning" : " warnings") : "",
    ].filter(Boolean);
    return counts.length ? counts.join(", ") + "." : "Page accepted by the firmware parser.";
  });
</script>

<div class="section-heading">
  <h2 id="validation-title">Firmware validation</h2>
  <button id="validate" type="button" onclick={oncheck}>Check page</button>
</div>
<p id="validation-summary" role="status">{summary}</p>
<ul class="message-list diagnostics" aria-label="Firmware diagnostics" hidden={!diagnostics.length}>
  {#each diagnostics.slice(0, limit) as { line, setting, message, warning }, index (index)}
    <li data-warning={warning || undefined}>{#if line}<button type="button" onclick={() => onjump(line)}>Line {line}</button>{/if}{#if setting}<code>{setting}</code>{" "}{/if}{message}</li>
  {/each}
  {#if diagnostics.length > limit}
    <li>{diagnostics.length - limit} more diagnostics. Fix the lines above and check again.</li>
  {/if}
</ul>
