<script lang="ts">
  import { nameError } from "../lib/field-errors.ts";
  import { colorText, eventCommands, eventName, gestureLabels, gestures, keyModel, keySetting } from "../lib/page-model.ts";
  import type { EditorState } from "./editor-state.svelte.ts";
  import FeedbackFields from "./FeedbackFields.svelte";
  import FeedbackSource from "./FeedbackSource.svelte";
  import LedAnimationField from "./LedAnimationField.svelte";
  import LedColorField from "./LedColorField.svelte";

  interface Props {
    editor: EditorState;
    /** Writes `name` in the selected switch's section; `list` replaces every earlier line of it. */
    onset: (name: string, value: string, list?: boolean) => void;
    onlearn: () => void;
  }

  let { editor, onset, onlearn }: Props = $props();

  const ledModes = [
    ["normal", "Independent"], ["tap", "Tap tempo"], ["momentary", "Lit while held"],
    ["momentary_inverse", "Lit until pressed"], ["select", "Scene group 1"], ["select1", "Scene group 2"],
    ["select2", "Scene group 3"], ["select3", "Scene group 4"], ["select4", "Scene group 5"], ["select5", "Scene group 6"],
  ];
  const snippets = [
    ["+ CC", "[1][CC][80][127]"], ["+ PC", "[1][PC][0][-]"], ["+ CC ramp", "[1][CCRamp][7][0][127][2000][reverse]"], ["+ Tap tempo", "[1][CC][30][autotap]"],
    ["+ SysEx", "[SysEx][0x7E][0x7F][0x06][0x01][END]"], ["+ Next page", "[preset][value_inc]"],
    ["+ Previous page", "[preset][value_dec]"], ["+ Page picker", "[page_picker]"], ["+ MIDI panic", "[panic]"],
  ];

  const gestureLedChoices = [
    ["[off]", "The current step"], ["[short][short][long]", "Short, short, long toggles"],
    ["[short][long][long]", "Short, long, long toggles"],
  ];

  const gestureLeds = $derived(keySetting(editor.page, editor.selectedKey, "ledgesture"));
  const key = $derived(keyModel(editor.page, editor.selectedKey));
  let cycleLength = $derived(key.steps);
  const storedName = $derived(eventName(editor.page, editor.selectedKey, editor.actionSetting));
  let actionName = $derived(storedName);
  let nameField: HTMLInputElement;
  let commands = $derived(eventCommands(editor.page, editor.selectedKey, editor.actionSetting));
  let commandsField: HTMLTextAreaElement;

  $effect(() => nameField.setCustomValidity(actionName === storedName ? "" : nameError(actionName)));

  function commitCycleLength(input: HTMLInputElement) {
    if (!input.reportValidity()) return;
    onset("keytimes", "[" + input.value + "]");
    editor.step = editor.currentStep;
  }

  function commitActionName(input: HTMLInputElement) {
    if (!input.reportValidity()) return;
    const label = actionName.trim();
    onset(editor.actionSetting + "_name", label ? "[" + label + "]" : "[]");
  }

  function commitCommands(text: string) {
    commands = text.replace(/\s*\n\s*/g, " ").trim();
    onset(editor.actionSetting, commands, true);
  }

  function appendCommand(command: string) {
    commitCommands([commands.trim(), command].filter(Boolean).join(" "));
    commandsField.focus();
  }
</script>

<div class="form-grid switch-settings">
  <label><span id="led-mode-label">LED mode</span>
    <select aria-labelledby="led-mode-label" value={key.ledMode} onchange={(event) => onset("ledmode", "[" + event.currentTarget.value + "]")}>
      {#each ledModes as [value, name] (value)}<option {value}>{name}</option>{/each}
    </select>
  </label>
  <label><span id="led-control-label">LED control</span>
    <select aria-labelledby="led-control-label" value={keySetting(editor.page, editor.selectedKey, "ledcontrol", "[local]")}
      onchange={(event) => onset("ledcontrol", event.currentTarget.value)}>
      <option value="[local]">Pedal and host</option>
      <option value="[host]">Host only</option>
    </select>
  </label>
  <label><span id="led-reset-label">Reset on scene change</span>
    <select aria-labelledby="led-reset-label" value={keySetting(editor.page, editor.selectedKey, "ledreset")}
      onchange={(event) => onset("ledreset", event.currentTarget.value)}>
      <option value="[off]">Never</option>
      {#each ledModes.filter(([value]) => value.startsWith("select")) as [value, name] (value)}<option value={"[" + value + "]"}>{name}</option>{/each}
    </select>
  </label>
  <label>Cycle length
    <input id="key-times" bind:value={cycleLength} onchange={(event) => commitCycleLength(event.currentTarget)}
      type="number" min="1" max="10" step="1" required>
  </label>
  <label><span id="gesture-label">Gesture</span>
    <select aria-labelledby="gesture-label" bind:value={editor.gesture}>
      {#each gestures as gesture (gesture)}<option value={gesture}>{gestureLabels[gesture]}</option>{/each}
    </select>
  </label>
  <label><span id="cycle-step-label">Cycle step</span>
    <select aria-labelledby="cycle-step-label" bind:value={() => String(editor.currentStep), (step) => (editor.step = Number(step))}>
      {#each { length: editor.stepCount }, index (index)}<option value={String(index + 1)}>{index + 1}</option>{/each}
    </select>
  </label>
</div>
<label>Action name
  <input bind:this={nameField} id="action-name" bind:value={actionName} onchange={(event) => commitActionName(event.currentTarget)}
    maxlength="31" pattern="[^\[\]]*" placeholder="Clean, Tap tempo, Scene 1…">
</label>
<label>Commands
  <textarea bind:this={commandsField} bind:value={commands} onchange={() => commitCommands(commands)}
    rows="3" spellcheck="false" placeholder="[1][CC][80][127]" aria-describedby="command-help"></textarea>
</label>
<div class="snippets" role="group" aria-label="Append command examples">
  {#each snippets as [label, command] (command)}
    <button type="button" onclick={() => appendCommand(command)}>{label}</button>
  {/each}
</div>
<button id="learn-midi" type="button" disabled={editor.busy} onclick={onlearn}>Learn MIDI</button>
<p id="command-help" class="hint">Commands run left to right. The SysEx example sends an Identity Request.</p>
<FeedbackFields feedback={key.feedback} stepCount={key.steps} oncommit={(setting) => onset("feedback", setting)} />
<details>
  <summary>More feedback sources</summary>
  <p class="hint" id="feedback-sources-help">Each source shows the LED colors of the step with its number while it is on. The highest source that is on wins.</p>
  <div class="form-grid">
    {#each [2, 3, 4] as source (source)}
      <FeedbackSource {source} value={keySetting(editor.page, editor.selectedKey, "feedback" + source)}
        oncommit={(setting) => onset("feedback" + source, setting)} />
    {/each}
  </div>
</details>
<details class="led-settings">
  <summary>LED colors</summary>
  <p class="hint">A preset sets the whole ring. Custom hex accepts one RGB value or three for individual LEDs.</p>
  <div class="form-grid">
    <LedColorField id="led-idle" legend="Idle" presetLabel="Idle color preset" label="Idle LED colors"
      placeholder="[0x287BFF]" value={colorText(editor.page, editor.selectedKey, 0)}
      oncommit={(colors) => onset("ledcolor0", colors)} />
    <LedColorField id="led-step" legend="Selected cycle step" presetLabel="Step color preset"
      label="Selected step LED colors" placeholder="[0x287BFF][0xFFFFFF][0x287BFF]"
      value={colorText(editor.page, editor.selectedKey, editor.currentStep)}
      oncommit={(colors) => onset("ledcolor" + editor.currentStep, colors)} />
    <label>LEDs show
      <select value={gestureLeds} onchange={(event) => onset("ledgesture", event.currentTarget.value)}>
        {#each gestureLedChoices as [value, name] (value)}<option {value}>{name}</option>{/each}
        {#if !gestureLedChoices.some(([value]) => value === gestureLeds)}<option value={gestureLeds}>{gestureLeds}</option>{/if}
      </select>
    </label>
    <LedAnimationField label="Idle animation" value={keySetting(editor.page, editor.selectedKey, "ledanim0")}
      oncommit={(animation) => onset("ledanim0", animation)} />
    <LedAnimationField label="Step animation" value={keySetting(editor.page, editor.selectedKey, "ledanim" + editor.currentStep)}
      oncommit={(animation) => onset("ledanim" + editor.currentStep, animation)} />
  </div>
</details>
