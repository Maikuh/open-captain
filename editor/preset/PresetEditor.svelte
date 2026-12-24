<script lang="ts">
  import { onMount } from "svelte";
  import ModelSelect from "../components/ModelSelect.svelte";
  import { captainModels } from "../lib/models.ts";
  import ApplyDialog from "./ApplyDialog.svelte";
  import InstallDialog from "./InstallDialog.svelte";
  import LearnDialog from "./LearnDialog.svelte";
  import LivePanel from "./LivePanel.svelte";
  import NavigationPanel from "./NavigationPanel.svelte";
  import PageManager from "./PageManager.svelte";
  import PageSettings from "./PageSettings.svelte";
  import { PresetController, type EditorView } from "./preset-controller.ts";
  import SetupDialog from "./SetupDialog.svelte";
  import Simulator from "./Simulator.svelte";
  import SourcePanel from "./SourcePanel.svelte";
  import SwitchInspector from "./SwitchInspector.svelte";
  import SwitchPicker from "./SwitchPicker.svelte";
  import ValidationPanel from "./ValidationPanel.svelte";

  let { monitorUrl, docsUrl }: { monitorUrl: string; docsUrl: string } = $props();
  const controller = new PresetController();
  const { state: editor, history, setup } = controller;
  const canApply = typeof window.showDirectoryPicker === "function" && typeof window.showSaveFilePicker === "function";
  // Fields whose own constraints, rather than the firmware, decide whether a download may go ahead.
  const checkedFields = ["page-slot", "action-name", "key-times", "led-idle", "led-step"];
  let shell: HTMLDivElement;
  let setupDialog: SetupDialog;
  let applyDialog: ApplyDialog;
  let installDialog: InstallDialog;
  let learnDialog: LearnDialog;
  let switchPicker: SwitchPicker;
  let sourcePanel: SourcePanel;
  // Hidden until the stored session is back, so the blank start page never flashes.
  let restoring = $state(true);

  const view: EditorView = {
    focusSwitch: () => switchPicker.focusSelected(),
    showSourceLine: (line) => sourcePanel.showLine(line),
    focusCheck: () => shell.querySelector<HTMLButtonElement>("#validate")?.focus(),
    checkFields() {
      const fields = [...checkedFields.map((id) => shell.querySelector<HTMLInputElement>("#" + id)),
        ...shell.querySelectorAll<HTMLInputElement>("[data-setting]")];
      const invalid = fields.find((input) => input && !input.validity.valid);
      if (!invalid) return true;
      const disclosure = invalid.closest("details");
      if (disclosure) disclosure.open = true;
      invalid.reportValidity();
      return false;
    },
  };

  onMount(() => {
    const unsubscribe = captainModels.subscribe((model) => controller.setModel(model));
    void controller.start(view).finally(() => (restoring = false));
    return () => {
      unsubscribe();
      void controller.saveNow();
    };
  });

  function shortcut(event: KeyboardEvent) {
    const target = event.target as HTMLElement;
    if (event.isComposing || event.altKey || !(event.ctrlKey || event.metaKey) || !shell.contains(target) ||
        shell.querySelector("dialog[open]")) return;
    const key = event.key.toLowerCase();
    if (key !== "z" && (key !== "y" || !event.ctrlKey)) return;
    // Other fields keep their own undo; the source shares the editor's history.
    if (target.id !== "source" && target.matches("input, textarea, [contenteditable]")) return;
    event.preventDefault();
    controller.restoreEdit(key === "y" || event.shiftKey);
  }

  function beforeUnload(event: BeforeUnloadEvent) {
    void controller.saveNow();
    if (!controller.unsaved) return;
    event.preventDefault();
    event.returnValue = true;
  }
</script>

<svelte:window onbeforeunload={beforeUnload} onpagehide={() => controller.saveNow()} />
<svelte:document onkeydown={shortcut}
  onvisibilitychange={() => { if (document.visibilityState === "hidden") void controller.saveNow(); }} />

<div bind:this={shell} class="preset-shell" data-restoring={restoring || undefined}>
  <SetupDialog bind:this={setupDialog} {editor} {setup} host={controller.setupHost} />
  <ApplyDialog bind:this={applyDialog} {editor} host={controller.setupHost} />
  <InstallDialog bind:this={installDialog} {editor} {docsUrl} ondownload={(name, blob) => controller.setupHost.downloadFile(name, blob)} />
  <LearnDialog bind:this={learnDialog} {editor} onapply={(commands, replace) => controller.applyLearned(commands, replace)} />
  <div id="model-select"><ModelSelect id="preset-model" /></div>
  <div id="page-manager">
    <PageManager {editor} {history} {canApply}
      oncreate={(starter) => controller.createPage(starter)} onopen={(files) => controller.openFiles(files)}
      ondownload={() => controller.downloadPage()} ondownloadall={() => controller.downloadAll()}
      onrestore={(redo) => controller.restoreEdit(redo)} onclose={() => controller.closePage()}
      onselect={(slot) => controller.choosePage(slot)}
      onopensetup={() => setupDialog.show()} onapply={() => applyDialog.show()} oninstall={() => installDialog.show()}
      onkeep={() => controller.keepThisVersion()} />
  </div>
  <div class="workspace">
    <section id="page-settings" class="page-panel" aria-labelledby="page-title">
      <PageSettings {editor} onset={(name, value, list) => controller.setProperty("globalsetup", name, value, list)}
        onmove={(slot) => controller.moveSlot(slot)} />
    </section>
    <section class="switch-panel" aria-labelledby="switch-title">
      <div id="switch-picker">
        <SwitchPicker bind:this={switchPicker} {editor} {monitorUrl} onselect={(key) => controller.selectSwitch(key)} />
      </div>
      <div id="switch-inspector">
        <SwitchInspector {editor} onset={(name, value, list) => controller.setSwitchProperty(name, value, list)}
          onlearn={() => learnDialog.show()} />
      </div>
    </section>
  </div>
  <SourcePanel bind:this={sourcePanel} {editor} onedit={(text) => controller.edit(text, true)}
    onblur={() => history.endTyping()} onhistory={(redo) => controller.restoreEdit(redo)} />
  <Simulator {editor} />
  <LivePanel {editor} onfollow={(key, slot) => controller.followPedal(key, slot)} />
  <section class="validation" aria-labelledby="validation-title">
    <ValidationPanel {editor} oncheck={() => controller.checkPage()} onjump={(line) => sourcePanel.showLine(line)} />
  </section>
  <section class="validation" aria-labelledby="navigation-title">
    <NavigationPanel {editor} oncheck={() => controller.checkNavigation()} onopen={(slot, link) => controller.showLink(slot, link)} />
  </section>
</div>
