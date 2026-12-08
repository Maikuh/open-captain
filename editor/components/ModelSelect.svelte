<script lang="ts">
  import { onMount } from "svelte";
  import { captainModels } from "../lib/models.ts";

  let { id }: { id: string } = $props();
  // The stored model is only known in the browser; start from the default so hydration matches.
  let selected = $state(captainModels.models[0].id);

  onMount(() => captainModels.subscribe((model) => (selected = model.id)));
</script>

<div class="device-selection">
  <label for={id}>Captain model</label>
  <select {id} bind:value={() => selected, (model) => captainModels.select(model)}>
    {#each captainModels.models as { id: value, name } (value)}<option {value}>{name}</option>{/each}
  </select>
</div>
