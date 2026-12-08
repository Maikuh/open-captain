<script lang="ts">
  import { flushSync } from "svelte";
  import type { KeyFeedback } from "../lib/validator.ts";

  interface Props {
    feedback: KeyFeedback | null;
    /** The switch's cycle length; step mappings may not exceed it. */
    stepCount: number;
    oncommit: (setting: string) => void;
  }

  let { feedback, stepCount, oncommit }: Props = $props();
  const defaults = [1, 0, 0, 127];

  let kind = $derived(feedback?.kind ?? "off");
  let numbers = $derived.by(() => {
    const values = !feedback ? [] : feedback.kind === "cc" ? [feedback.channel, feedback.number, feedback.off, feedback.on] :
      feedback.kind === "pcsteps" ? [feedback.channel] : [feedback.channel, feedback.number];
    return defaults.map((fallback, index) => values[index] ?? fallback);
  });
  let stepsText = $derived(feedback?.kind.endsWith("steps") ? feedback.steps.join(", ") : "");

  const usesSteps = $derived(kind.endsWith("steps"));
  const enabled = $derived([kind !== "off", kind !== "off" && kind !== "pcsteps", kind === "cc", kind === "cc"]);
  const fields: HTMLInputElement[] = [];
  let stepsField = $state<HTMLInputElement>();

  $effect(() => {
    void feedback;
    for (const field of fields) field?.setCustomValidity("");
    stepsField?.setCustomValidity("");
  });

  function commit(event: Event) {
    // Render the fields the new message kind uses before reading them.
    flushSync();
    const [, , off, on] = fields;
    on?.setCustomValidity(enabled[3] && numbers[2] === numbers[3] ? "Use different on and off values." : "");
    const active = fields.filter((field, index) => enabled[index] && field);
    if (active.some((field) => !field.reportValidity())) return;
    const setting: (string | number)[] = [kind.toUpperCase(), ...numbers.filter((_, index) => enabled[index])];
    if (usesSteps && stepsField) {
      const values = stepsText.split(",").map((value) => value.trim());
      const mapped = values.filter((value) => value !== "-").map(Number);
      const valid = values.length <= stepCount && mapped.length > 0 &&
        values.every((value) => value === "-" || /^(?:\d+|0x[0-9a-f]+)$/i.test(value) && Number(value) <= 127) &&
        new Set(mapped).size === mapped.length;
      if (!valid) {
        // Choosing a step mapping should lead to its values, not report the empty field as an error.
        if ((event.target as HTMLElement).id === "feedback-kind" && !stepsText) { stepsField.focus(); return; }
        stepsField.setCustomValidity("Enter a unique value from 0 to 127 or a dash for each mapped step.");
        stepsField.reportValidity();
        return;
      }
      stepsField.setCustomValidity("");
      setting.push(...values.map((value) => value === "-" ? value : Number(value)));
    }
    oncommit(setting.map((value) => "[" + value + "]").join(""));
  }
</script>

<details>
  <summary>Incoming MIDI feedback</summary>
  <fieldset class="form-grid" onchange={commit}>
    <legend>Feedback for the selected switch</legend>
    <label><span id="feedback-kind-label">Message</span>
      <select id="feedback-kind" aria-labelledby="feedback-kind-label" bind:value={kind}>
        <option value="off">Off</option>
        <option value="cc">Control Change</option>
        <option value="pc">Program Change</option>
        <option value="ccsteps">Control Change by step</option>
        <option value="pcsteps">Program Change by step</option>
      </select>
    </label>
    {#if enabled[0]}
      <label>Channel <input bind:this={fields[0]} bind:value={numbers[0]} type="number" min="1" max="16" required></label>
    {/if}
    {#if enabled[1]}
      <label>{kind === "pc" || kind === "pcsteps" ? "Program number" : "CC number"}
        <input bind:this={fields[1]} bind:value={numbers[1]} type="number" min="0" max="127" required>
      </label>
    {/if}
    {#if enabled[2]}
      <label>Off value <input bind:this={fields[2]} bind:value={numbers[2]} type="number" min="0" max="127" required></label>
      <label>On value <input bind:this={fields[3]} bind:value={numbers[3]} type="number" min="0" max="127" required></label>
    {/if}
    {#if usesSteps}
      <label>Values by step
        <input bind:this={stepsField} bind:value={stepsText} oninput={() => stepsField?.setCustomValidity("")}
          type="text" spellcheck="false" aria-describedby="feedback-steps-help">
      </label>
    {/if}
  </fieldset>
  <p class="hint">A matching message updates the switch without running its commands.</p>
  {#if usesSteps}
    <p class="hint" id="feedback-steps-help">Enter values separated by commas, starting at step 1. Use a dash to skip a step. The next press runs the step after the matched value.</p>
  {/if}
</details>
