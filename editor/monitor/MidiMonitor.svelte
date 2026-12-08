<script lang="ts">
  import { onMount } from "svelte";
  import { captainModels, type DeviceModel } from "../lib/models.ts";
  import ActivityPanel from "./ActivityPanel.svelte";
  import ClockTools from "./ClockTools.svelte";
  import ConnectionPanel from "./ConnectionPanel.svelte";
  import MessageComposer from "./MessageComposer.svelte";
  import { ActivityLog } from "./activity-log.svelte.ts";
  import { MessageDraft } from "./message-draft.svelte.ts";
  import { ClockInput, ClockOutput } from "./midi-clock.svelte.ts";
  import { MidiConnection } from "./midi-connection.svelte.ts";

  // The stored model is only known in the browser; start from the default so hydration matches.
  let model = $state.raw<DeviceModel>(captainModels.models[0]);
  const log = new ActivityLog((key) => captainModels.label(model, key));
  const draft = new MessageDraft();
  const clockInput = new ClockInput();
  const connection = new MidiConnection({
    message(event) {
      if (event.data?.[0] === 0xf8) clockInput.tick(event.timeStamp);
      log.receive(event);
    },
    port: (port, state) => log.recordPort(port, state),
    input: (port) => clockInput.reset(Boolean(port)),
    outputsChanged: () => clockOutput.checkOutput(),
    release: () => clockOutput.stop("Clock disconnected.", true),
  });
  const clockOutput = new ClockOutput(connection, log);

  // Test links from the editor, such as #model=10s&switch=2&mode=led&color=00ff00.
  function applyTest() {
    const test = new URLSearchParams(window.location.hash.slice(1));
    const testSwitch = test.get("switch");
    const legacyModel = testSwitch?.length === 1 && captainModels.keyOrder.includes(testSwitch) ? "10s" : null;
    captainModels.select(test.get("model") ?? legacyModel);
    draft.applyTest(test, model);
  }

  function stopWhenHidden() {
    if (document.hidden) clockOutput.stop("Clock stopped when the tab became hidden.");
  }

  onMount(() => {
    connection.checkSupport();
    const unsubscribe = captainModels.subscribe((next) => {
      model = next;
      draft.setModel(next);
    });
    applyTest();
    window.addEventListener("hashchange", applyTest);
    document.addEventListener("visibilitychange", stopWhenHidden);
    return () => {
      unsubscribe();
      window.removeEventListener("hashchange", applyTest);
      document.removeEventListener("visibilitychange", stopWhenHidden);
      connection.disconnect();
    };
  });
</script>

<div class="tool-body monitor">
  <div class="intro">
    <p>Watch USB MIDI from your pedal and send feedback to it.</p>
  </div>
  <div class="device-selection">
    <label for="monitor-model">Captain model</label>
    <select id="monitor-model" bind:value={() => model.id, (id) => captainModels.select(id)}>
      {#each captainModels.models as { id, name } (id)}<option value={id}>{name}</option>{/each}
    </select>
  </div>

  <ConnectionPanel {connection}
    onoutputchange={() => { clockOutput.stop("Clock stopped after changing the output."); draft.status = { text: "" }; }}
    ondisconnect={() => (draft.status = { text: "" })} />

  <div class="grid">
    <ActivityPanel {log} />
    <div class="side">
      <MessageComposer {draft} {connection} {log} {model} />
      <ClockTools {connection} {clockInput} {clockOutput} />
    </div>
  </div>
</div>

<style>
  .grid { display: grid; grid-template-columns: minmax(0, 2.15fr) minmax(16rem, 1fr); gap: 1.4rem; }
  .side { min-width: 0; border: 1px solid var(--border); background: var(--panel); padding: 1rem; align-self: start; }
  .monitor :global(button:disabled) { cursor: default; }

  @media (max-width: 46rem) {
    .grid { grid-template-columns: minmax(0, 1fr); }
  }
</style>
