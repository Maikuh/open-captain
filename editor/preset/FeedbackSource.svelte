<script lang="ts">
  import { feedbackSourceError } from "../lib/field-errors.ts";

  interface Props {
    /** The source number, which is also the color step it shows. */
    source: number;
    value: string;
    oncommit: (setting: string) => void;
  }

  let { source, value, oncommit }: Props = $props();
  let text = $derived(value === "[off]" ? "" : value);
  let field: HTMLInputElement;

  $effect(() => field.setCustomValidity(feedbackSourceError(text)));
</script>

<label>Source {source}
  <input bind:this={field} bind:value={text} type="text" spellcheck="false" placeholder="[CC][1][22][0][127]"
    aria-describedby="feedback-sources-help" onchange={() => { if (field.reportValidity()) oncommit(text.trim() || "[off]"); }}>
</label>
