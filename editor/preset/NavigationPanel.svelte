<script lang="ts">
  import type { PageLink } from "../lib/validator.ts";
  import type { EditorState } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
    oncheck: () => void;
    onopen: (slot: number, link: PageLink) => void;
  }

  let { editor, oncheck, onopen }: Props = $props();
  let rows = $derived(editor.navigation?.rows ?? []);
</script>

<div class="section-heading">
  <h2 id="navigation-title">Page navigation</h2>
  <button type="button" onclick={oncheck}>Check navigation</button>
</div>
<p class="hint">Open all the pages you plan to use together for an accurate preview.</p>
<p role="status">{editor.navigation?.summary ?? ""}</p>
<ul class="navigation-results" aria-label="Page links" hidden={!rows.length}>
  {#each rows as row, index (index)}
    <li><button type="button" onclick={() => onopen(row.slot, row.link)}>{row.origin}</button><span data-warning={row.warning || undefined}>{row.message}</span></li>
  {/each}
  {#if editor.navigation?.more}
    <li>{editor.navigation.more} additional results.</li>
  {/if}
</ul>
