<script lang="ts">
  import { captainModels, type DeviceModel } from "../lib/models.ts";

  interface Props {
    model: DeviceModel;
    label: string;
    /** Pressed switches as bits in firmware switch order. */
    held: number;
    /** Three CSS colors per ring, by switch index. */
    colors: (index: number) => string[];
    disabled?: boolean;
    onpress: (index: number) => void;
  }

  let { model, label, held, colors, disabled = false, onpress }: Props = $props();
  const switches = $derived(model.keys.map((key) => ({ key, index: captainModels.keyOrder.indexOf(key) })));
</script>

<div class="switches simulator-switches" role="group" aria-label={label}
  style:--switch-columns={model.rows[0].length} data-vertical={model.segmented || undefined}>
  {#each switches as { key, index } (key)}
    {@const ring = colors(index)}
    <button type="button" class="footswitch simulator-switch" {disabled} onclick={() => onpress(index)}
      aria-pressed={Boolean(held & (1 << index))}
      title={ring.every((color) => color === "#000000") ? "Ring off" : ring.join(" ")}>
      {captainModels.label(model, key)}
      <span class="simulator-ring" aria-hidden="true">
        {#each ring as color, led (led)}<i style:background-color={color}></i>{/each}
      </span>
    </button>
  {/each}
</div>
