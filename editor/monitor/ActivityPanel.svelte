<script lang="ts">
  import { hexBytes } from "../lib/midi-messages.ts";
  import type { ActivityLog, LogEntry } from "./activity-log.svelte.ts";

  let { log }: { log: ActivityLog } = $props();

  const rawPreviewLimit = 256;
  const channels = Array.from({ length: 16 }, (_, index) => String(index + 1));
  const types = [
    ["note", "Notes"], ["cc", "Control Change"], ["pc", "Program Change"], ["pitch", "Pitch Bend"],
    ["pressure", "Aftertouch"], ["sysex", "SysEx"], ["system", "System Common"],
    ["realtime", "System Real-Time"], ["connection", "Connection"],
  ];

  let captureStatus = $state("");
  let selectedPortLabel = "";
  let scroll: HTMLElement;
  let follow = true;
  let scrollTop = 0;

  const ports = $derived.by(() => {
    const names = new Map(log.entries.map(({ port, name, portType }) => [port, name + " (" + portType + ")"]));
    // Keep the chosen port listed after its events scroll out of the log.
    if (log.filter.port && !names.has(log.filter.port)) names.set(log.filter.port, selectedPortLabel);
    return names;
  });

  $effect.pre(() => {
    void log.matching;
    if (!scroll) return;
    follow = scroll.scrollHeight - scroll.clientHeight - scroll.scrollTop < 12;
    scrollTop = scroll.scrollTop;
  });

  $effect(() => {
    void log.matching;
    scroll.scrollTop = follow ? scroll.scrollHeight : scrollTop;
  });

  function setFilter(key: keyof ActivityLog["filter"], value: string) {
    if (key === "port") selectedPortLabel = ports.get(value) ?? "";
    log.filter[key] = value;
    captureStatus = log.matching.length + " matching events.";
  }

  function preview({ bytes, size }: LogEntry) {
    return hexBytes(bytes!.subarray(0, rawPreviewLimit)) +
      (size > rawPreviewLimit ? " … +" + (size - rawPreviewLimit) + " bytes" : "");
  }

  function exportLog() {
    const { count, file } = log.exportJson();
    if (!count) return;
    const url = URL.createObjectURL(file);
    const link = document.createElement("a");
    link.href = url;
    link.download = "open-captain-midi.json";
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1500);
    captureStatus = "Exported " + count + " events.";
  }

  function clear() {
    log.clear();
    captureStatus = "Activity cleared.";
  }
</script>

<section class="activity" aria-labelledby="activity-title">
  <div class="section-heading">
    <h2 id="activity-title">Activity</h2>
    <div class="actions">
      <button type="button" aria-pressed={log.paused} onclick={() => (log.paused = !log.paused)}>Pause input</button>
      <button type="button" onclick={clear}>Clear</button>
      <button type="button" disabled={!log.matching.length} onclick={exportLog}>Export JSON</button>
    </div>
  </div>
  <label class="check hint"><input type="checkbox" bind:checked={log.showClock}> Show clock and active sensing</label>
  <div class="form-grid filters">
    <label>Filter port
      <select bind:value={() => log.filter.port, (value) => setFilter("port", value)}>
        <option value="">All ports</option>
        {#each ports as [id, name] (id)}<option value={id}>{name}</option>{/each}
      </select>
    </label>
    <label>Filter channel
      <select bind:value={() => log.filter.channel, (value) => setFilter("channel", value)}>
        <option value="">All channels</option>
        {#each channels as channel (channel)}<option value={channel}>{channel}</option>{/each}
      </select>
    </label>
    <label>Message type
      <select bind:value={() => log.filter.type, (value) => setFilter("type", value)}>
        <option value="">All events</option>
        {#each types as [value, name] (value)}<option {value}>{name}</option>{/each}
      </select>
    </label>
  </div>
  <div class="scroll" bind:this={scroll} tabindex="0" role="region" aria-label="MIDI activity log">
    <p class="empty" hidden={log.matching.length > 0}>
      {log.entries.length ? "No events match these filters." : "Select an input and press a footswitch to begin."}
    </p>
    <ol role="list">
      {#each log.matching as entry (entry.id)}
        <li class="row" data-kind={entry.state}>
          <span class="time">{(entry.time / 1000).toFixed(3)} s</span>
          <div class="detail"><span class="direction">{entry.direction}</span>{entry.detail}<span class="port">{entry.name}</span></div>
          {#if entry.bytes?.length}<code class="bytes">{preview(entry)}</code>{/if}
        </li>
      {/each}
    </ol>
  </div>
  <p class="hint">Time is measured from when this tab opened. The log keeps the latest 250 events.</p>
  <p class="hint capture-status" role="status">{captureStatus}</p>
</section>

<style>
  .activity { min-width: 0; }
  .actions { display: flex; gap: .5rem; align-items: center; flex-wrap: wrap; }
  .check { display: inline-flex; gap: .45rem; align-items: center; }
  button[aria-pressed="true"] { border-color: var(--accent); color: var(--accent); }
  .filters { margin-top: .55rem; }
  .capture-status:empty { margin: 0; }
  .scroll {
    height: min(23rem, 56vh);
    overflow: auto;
    background: var(--field);
    border: 1px solid var(--border);
    border-radius: .35rem;
    margin-top: .6rem;
  }
  .empty { padding: .75rem; margin: 0; }
  ol { list-style: none; margin: 0; padding: 0; }
  .row {
    display: grid;
    grid-template-columns: 6.2rem minmax(0, 1fr);
    column-gap: .8rem;
    row-gap: .25rem;
    align-items: baseline;
    padding: .6rem .75rem;
    border-bottom: 1px solid var(--border);
    font-size: .85rem;
    overflow-wrap: anywhere;
  }
  .time, .port { color: var(--muted); }
  .time { font-variant-numeric: tabular-nums; grid-row: 1 / span 2; }
  .detail, .bytes { grid-column: 2; }
  .direction { color: var(--accent); font-weight: 650; margin-inline-end: .4rem; }
  [data-kind="disconnected"] .direction { color: var(--danger); }
  .port::before { content: " · "; }
  .bytes { color: var(--muted); font-size: .8rem; white-space: pre-wrap; }

  @media (max-width: 46rem) {
    .scroll { height: min(17rem, 48vh); }
  }
  @media (max-width: 30rem) {
    .row { grid-template-columns: 4.5rem minmax(0, 1fr); gap: .2rem .4rem; }
  }
</style>
