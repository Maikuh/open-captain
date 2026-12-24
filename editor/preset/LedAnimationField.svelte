<script lang="ts">
  interface Props {
    label: string;
    /** The bracketed animation, or "[off]". */
    value: string;
    oncommit: (animation: string) => void;
  }

  let { label, value, oncommit }: Props = $props();

  const choices: [string, string][] = [
    ["[off]", "Steady"], ["[flash][500]", "Flash"], ["[flash][beat]", "Flash on the beat"],
    ["[spin][500]", "Spin"], ["[spin][beat]", "Spin on the beat"],
  ];
  const custom = $derived(choices.some(([choice]) => choice === value) ? "" : value);
</script>

<label>{label}
  <select {value} onchange={(event) => oncommit(event.currentTarget.value)}>
    {#each choices as [choice, name] (choice)}<option value={choice}>{name}</option>{/each}
    {#if custom}<option value={custom}>{custom} ms</option>{/if}
  </select>
</label>
