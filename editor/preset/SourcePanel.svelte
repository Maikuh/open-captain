<script lang="ts">
  import type { EditorState } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
    onedit: (text: string) => void;
    onblur: () => void;
    /** The browser's own undo and redo, which would bypass the editor's history. */
    onhistory: (redo: boolean) => void;
  }

  let { editor, onedit, onblur, onhistory }: Props = $props();
  let details: HTMLDetailsElement;
  let textarea: HTMLTextAreaElement;
  let invalid = $derived(editor.validation !== null && !editor.validation.valid &&
    editor.validation.diagnostics.some((diagnostic) => diagnostic.line && !diagnostic.warning));

  export function showLine(number: number) {
    const lines = editor.text.split("\n");
    const start = lines.slice(0, number - 1).reduce((offset, line) => offset + line.length + 1, 0);
    details.open = true;
    textarea.focus();
    textarea.setSelectionRange(start, start + (lines[number - 1]?.length ?? 0));
  }

  function beforeInput(event: InputEvent) {
    if (event.inputType !== "historyUndo" && event.inputType !== "historyRedo") return;
    event.preventDefault();
    onhistory(event.inputType === "historyRedo");
  }
</script>

<details bind:this={details} class="source-panel">
  <summary>Configuration text</summary>
  <p class="hint">Edit advanced settings or paste an existing page here.</p>
  <textarea bind:this={textarea} id="source" rows="12" aria-label="Configuration text" spellcheck="false"
    aria-invalid={invalid || undefined} aria-describedby={invalid ? "validation-summary" : undefined}
    bind:value={() => editor.text, onedit} {onblur} onbeforeinput={beforeInput}></textarea>
</details>
