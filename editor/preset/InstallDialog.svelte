<script lang="ts">
  import { checkPedal, firmwareFromDrive, installGuide, releasesUrl, stockUrl, type FirmwareKind } from "../lib/installation.ts";
  import { makeZipArchive } from "../lib/zip.ts";
  import type { EditorState, Status } from "./editor-state.svelte.ts";

  interface Props {
    editor: EditorState;
    docsUrl: string;
    ondownload: (name: string, blob: Blob) => void;
  }

  let { editor, docsUrl, ondownload }: Props = $props();
  let dialog: HTMLDialogElement;
  let driveInput: HTMLInputElement;
  let kind = $state<FirmwareKind>("stock");
  let detected = $state(false);
  let status = $state<Status>({ text: "" });
  let verified = $state<Status>({ text: "" });
  let drive = $state.raw<File[]>([]);
  let busy = $state(false);

  const guide = $derived(installGuide(editor.model, kind));
  const kinds: [FirmwareKind, string][] = [
    ["stock", "Stock FW5"], ["circuitpython", "Stock before FW5"], ["open-captain", "Open Captain"],
  ];

  export function show() {
    status = verified = { text: "" };
    drive = [];
    detected = false;
    dialog.showModal();
  }

  async function check(): Promise<Status> {
    if (!window.isSecureContext || typeof navigator.requestMIDIAccess !== "function") {
      return { text: "Web MIDI is unavailable here. Use desktop Chrome or Edge, or choose the setup drive.", error: true };
    }
    let access;
    try {
      access = await navigator.requestMIDIAccess({ sysex: true });
    } catch {
      return { text: "MIDI access was blocked. Allow MIDI and SysEx in your browser and try again.", error: true };
    }
    const found = await checkPedal(access);
    if (!found.kind) return { text: "No MIDI Captain found over USB. Start it in play mode and connect it to this computer.", error: true };
    kind = found.kind;
    detected = true;
    const { identity } = found;
    if (identity) return { text: "Open Captain " + identity.version + " for " + identity.model + ", " + identity.install + "." };
    return { text: kind === "open-captain" ? "Open Captain, in a version that does not report its number." :
      kind === "stock" ? "Stock PaintAudio firmware." : "Stock PaintAudio firmware from before FW5." };
  }

  async function run(show: (result: Status) => void) {
    if (busy) return;
    busy = true;
    show({ text: "Looking for the pedal…" });
    try {
      show(await check());
    } finally {
      busy = false;
    }
  }

  function takeDrive() {
    const files = Array.from(driveInput.files ?? []);
    driveInput.value = "";
    if (!files.length) return;
    const found = firmwareFromDrive(files.map((file) => file.webkitRelativePath.split("/")[1]));
    if (!found) {
      drive = [];
      status = { text: "This folder is not a MIDI Captain setup drive. Choose the drive itself, not a folder on it.", error: true };
      return;
    }
    drive = files;
    kind = found;
    detected = true;
    status = { text: "Found a drive from " + kinds.find(([id]) => id === found)![1] + " with " + files.length + " files." };
  }

  async function backUp() {
    busy = true;
    try {
      const entries = await Promise.all(drive.map(async (file) => ({
        name: file.webkitRelativePath.split("/").slice(1).join("/"), bytes: new Uint8Array(await file.arrayBuffer()) })));
      ondownload("midi-captain-" + (kind === "open-captain" ? "open-captain" : "stock") + "-backup.zip", makeZipArchive(entries));
      status = { text: "Saved a backup of " + entries.length + " files. Eject the drive before continuing." };
    } catch {
      status = { text: "Could not read every file on the drive. Reconnect it and choose it again.", error: true };
    } finally {
      busy = false;
    }
  }
</script>

<dialog bind:this={dialog} class="editor-dialog" id="install-dialog" aria-labelledby="install-title">
  <h1 id="install-title">Install or update firmware</h1>
  <p>Steps for the {editor.model.name}. To change the model, close this and use the Captain model menu.</p>
  <section aria-labelledby="install-check">
    <h2 id="install-check">1. Check the pedal</h2>
    <div class="file-actions setup-actions">
      <button type="button" disabled={busy} onclick={() => run((result) => (status = result))}>Check over USB</button>
      <button type="button" disabled={busy} onclick={() => driveInput.click()}>Choose setup drive</button>
      <input bind:this={driveInput} type="file" webkitdirectory hidden onchange={takeDrive}>
      <label>Firmware on it now
        <select bind:value={kind} onchange={() => (detected = false)}>
          {#each kinds as [id, name] (id)}<option value={id}>{name}</option>{/each}
        </select>
      </label>
    </div>
    <p role="status" id="install-status" data-error={status.error || undefined}>{status.text}</p>
    {#if !detected}<p class="hint">Not detected yet. Check the pedal, or make sure the selected firmware is right.</p>{/if}
  </section>
  <section aria-labelledby="install-backup">
    <h2 id="install-backup">2. Back up its drive</h2>
    <p>{kind === "open-captain" ? "Open Menu → USB Setup, wait for OPENCP to mount, and choose it as the setup drive above." :
      (editor.model.segmented ? "Hold KEY0 while plugging in USB" : "Hold footswitch 1 at power-on") +
      " to mount the stock drive, and choose it above. Keep the factory UF2 for your exact model too, because you need it to go back."}</p>
    <button type="button" disabled={busy || !drive.length} onclick={backUp}>Download drive backup</button>
  </section>
  <section aria-labelledby="install-boot">
    <h2 id="install-boot">3. Open the boot drive</h2>
    <ol>{#each guide.bootloader as step (step)}<li>{step}</li>{/each}</ol>
    <p>{#if kind !== "open-captain" || !guide.persistent}<a href={stockUrl} rel="noopener" target="_blank">PaintAudio downloads</a> · {/if}<a
      href={docsUrl + "recovery/#" + guide.help} target="_blank">Recovery steps for this model</a></p>
  </section>
  <section aria-labelledby="install-copy">
    <h2 id="install-copy">4. Copy Open Captain</h2>
    <p>Download <code>{guide.file}</code> from the <a href={releasesUrl} rel="noopener" target="_blank">latest release</a> and copy it to <strong>RPI-RP2</strong>. The pedal restarts by itself.</p>
    {#if !guide.persistent}
      <p>This is a RAM trial. It leaves the stock firmware in place and ends when you turn off all power. Save your pages before then.</p>
    {/if}
  </section>
  <section aria-labelledby="install-verify">
    <h2 id="install-verify">5. Check the result</h2>
    <p>{guide.persistent ? "Wait for the pedal to start playing." : "Eject OPENCP and hold the resume switch until the pedal starts playing."} Then check it again.</p>
    <button type="button" disabled={busy} onclick={() => run((result) => (verified = kind === "open-captain" || result.error ? result :
      { text: result.text + " The install did not take. Open the boot drive and copy the file again.", error: true }))}>Verify install</button>
    <p role="status" id="install-verified" data-error={verified.error || undefined}>{verified.text}</p>
  </section>
  <form method="dialog" class="setup-close"><button type="submit">Close</button></form>
</dialog>
