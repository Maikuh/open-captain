import assert from "node:assert/strict";
import { mkdir, mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";
import type { Locator, Page } from "playwright";
import { makeZipArchive, readZipDirectory } from "../editor/lib/zip.ts";
import { runBrowserTests, waitText, type TestContext } from "./browser.ts";

declare global {
  interface Window {
    putFile(directory: FileSystemDirectoryHandle, name: string, text: string): Promise<void>;
    failWrite?: boolean;
  }
}

const original = "[GlobalSetup]\r\npage_name=[Original]\r\n";
const updated = "[GlobalSetup]\npage_name=[Updated]\n";
const cycle = "[GlobalSetup]\nledbright=[100]\n[key1]\nkeytimes=[3]\n" +
  "ledcolor1=[0xff0000]\nledcolor2=[0x00ff00]\nledcolor3=[0x0000ff]\n" +
  "short_up1=[1][PC][1][-]\nshort_up2=[1][PC][2][-]\nshort_up3=[1][PC][3][-]\n";

function file(name: string, text: string) {
  return { name, mimeType: "text/plain", buffer: Buffer.from(text) };
}

async function waitForSave(page: Page) {
  await page.getByText("Drafts saved in this browser.", { exact: true }).waitFor();
}

function pageName(page: Page) {
  return page.getByLabel("Page name", { exact: true });
}

async function rename(page: Page, name: string) {
  await pageName(page).fill(name);
  await pageName(page).press("Tab");
}

// The switch picker, its test link and the display preview follow the page and the model.
async function checkSwitchPicker(page: Page) {
  const picker = page.getByRole("group", { name: "Pick a footswitch" });
  const first = picker.getByRole("button", { name: "Switch 1, Assigned" });
  assert.equal(await first.getAttribute("aria-pressed"), "true");
  assert.equal(await page.getByRole("img", { name: "MIDI, program 000, classic theme" }).count(), 1);
  await picker.getByRole("button", { name: "Switch 2", exact: true }).click();
  assert.equal(await first.getAttribute("aria-pressed"), "false");
  assert.equal(await picker.getByRole("button", { name: "Switch 2", exact: true }).getAttribute("aria-pressed"), "true");
  const test = new URL(await page.getByRole("link", { name: "Test switch" }).getAttribute("href") ?? "", "https://editor.test");
  assert.equal(test.hash, "#model=10s&switch=2&mode=led&event=1&channel=16");

  await page.getByLabel("Captain model").selectOption("mini6");
  assert.equal(await picker.getByRole("button").count(), 6);
  assert.equal(await picker.getByRole("button", { name: "Switch 2", exact: true }).getAttribute("aria-pressed"), "true");
  await page.getByLabel("Captain model").selectOption("one");
  assert.equal(await picker.getByRole("button").count(), 1);
  assert.equal(await picker.getByRole("button", { name: "Switch KEY0, Assigned" }).getAttribute("aria-pressed"), "true");
  assert.equal(await page.getByRole("img", { name: "Display 000" }).count(), 1);
  await page.getByLabel("Captain model").selectOption("10s");
}

// The inspector shows and edits the selected switch, gesture and cycle step.
async function checkSwitchInspector(page: Page) {
  const source = page.getByLabel("Configuration text");
  const picker = page.getByRole("group", { name: "Pick a footswitch" });
  const commands = page.getByLabel("Commands", { exact: true });
  await picker.getByRole("button", { name: /^Switch 1\b/ }).click();
  assert.equal(await page.getByLabel("Cycle length").inputValue(), "3");
  await page.getByLabel("Gesture", { exact: true }).selectOption("short_up");
  assert.equal(await commands.inputValue(), "[1][PC][1][-]");
  await page.getByLabel("Cycle step").selectOption("2");
  assert.equal(await commands.inputValue(), "[1][PC][2][-]");
  assert.equal(await page.getByLabel("Selected step LED colors").inputValue(), "[0x00ff00]");

  await page.getByLabel("Action name").fill("Clean");
  await page.getByLabel("Action name").press("Tab");
  assert.match(await source.inputValue(), /short_up2_name = \[Clean\]/);
  await picker.getByRole("button", { name: "Switch 1, Clean" }).waitFor();
  await page.getByRole("button", { name: "+ CC" }).click();
  assert.match(await source.inputValue(), /short_up2 = \[1\]\[PC\]\[2\]\[-\] \[1\]\[CC\]\[80\]\[127\]/);
  assert.equal(await commands.inputValue(), "[1][PC][2][-] [1][CC][80][127]");

  await page.getByText("LED colors", { exact: true }).click();
  await page.getByLabel("Step color preset").selectOption("Red");
  assert.match(await source.inputValue(), /ledcolor2 = \[0xFF3030\]/);
  await page.getByLabel("Selected step LED colors").fill("[0xZZ]");
  await page.getByLabel("Selected step LED colors").press("Tab");
  assert.equal(await page.getByLabel("Selected step LED colors").evaluate((input: HTMLInputElement) => input.validity.valid), false);
  assert.match(await source.inputValue(), /ledcolor2 = \[0xFF3030\]/);

  await page.getByLabel("LED mode").selectOption("tap");
  assert.match(await source.inputValue(), /ledmode = \[tap\]/);
  const test = await page.getByRole("link", { name: "Test switch" }).getAttribute("href");
  assert.match(test ?? "", /mode=tempo&event=3&channel=16&color=FF3030$/);

  await page.getByLabel("Cycle length").fill("2");
  await page.getByLabel("Cycle length").press("Tab");
  assert.match(await source.inputValue(), /keytimes = \[2\]/);
  assert.deepEqual(await page.getByLabel("Cycle step").locator("option").allTextContents(), ["1", "2"]);

  await page.getByRole("button", { name: "Undo", exact: true }).click();
  assert.match(await source.inputValue(), /keytimes=\[3\]/);
  assert.equal(await page.getByLabel("Gesture", { exact: true }).inputValue(), "short_up");
  assert.equal(await page.getByLabel("Cycle step").inputValue(), "2");

  await page.getByRole("button", { name: "Learn MIDI" }).click();
  const learn = page.getByRole("dialog", { name: "Learn MIDI" });
  await learn.getByText("page1.txt · MIDI · Switch 1 · Short release · Step 2", { exact: true }).waitFor();
  await learn.getByRole("button", { name: "Cancel" }).click();
}

// New, download, undo, redo and close keep the page picker and status line in step.
async function checkPageManagement(page: Page) {
  const picker = page.getByLabel("Current page");
  const status = page.locator("#status");
  const button = (name: string) => page.getByRole("button", { name, exact: true });
  await button("New page").click();
  await waitText(status, "Created page2.txt.");
  assert.equal(await picker.inputValue(), "2");
  assert.deepEqual(await picker.locator("option").allTextContents(),
    ["page0.txt · Updated", "page1.txt · MIDI", "page2.txt · MIDI (unsaved)"]);

  const download = page.waitForEvent("download");
  await button("Download page").click();
  assert.equal((await download).suggestedFilename(), "page2.txt");
  await waitText(status, "Downloaded page2.txt.");
  assert.equal(await picker.locator("option:checked").textContent(), "page2.txt · MIDI");

  await button("Undo").click();
  await waitText(status, "Undid editor change.");
  assert.equal(await picker.inputValue(), "1");
  assert.equal(await picker.locator("option").count(), 2);
  assert.equal(await button("Redo").isEnabled(), true);
  await button("Redo").click();
  await waitText(status, "Redid editor change.");
  assert.equal(await picker.inputValue(), "2");
  assert.equal(await button("Redo").isDisabled(), true);

  await button("Close page").click();
  await waitText(status, "Closed page2.txt.");
  await button("New starter preset").click();
  await waitText(status, "Created page2.txt from the 10s (Gold, Blue, STD) starter preset.");
  page.once("dialog", (dialog) => dialog.accept());
  await button("Close page").click();
  await waitText(status, "Closed page2.txt.");
  assert.equal(await picker.inputValue(), "1");

  const zip = page.waitForEvent("download");
  await button("Download all (.zip)").click();
  assert.equal((await zip).suggestedFilename(), "open-captain-pages.zip");
  await waitText(status, "Downloaded 2 pages.");
  assert.deepEqual(await picker.locator("option").allTextContents(), ["page0.txt · Updated", "page1.txt · MIDI"]);
}

// Page settings show the page's values, write valid edits, and follow the model's controls.
async function checkPageSettings(page: Page) {
  const source = page.getByLabel("Configuration text");
  const status = page.locator("#status");
  const commit = async (label: string, value: string) => {
    await page.getByLabel(label, { exact: true }).fill(value);
    await page.getByLabel(label, { exact: true }).press("Tab");
  };
  assert.equal(await page.getByLabel("Page name").inputValue(), "MIDI");
  assert.equal(await page.getByLabel("LED brightness").inputValue(), "100");
  await commit("Page name", "Stage");
  assert.match(await source.inputValue(), /page_name = \[Stage\]/);
  assert.equal(await page.getByLabel("Current page").locator("option:checked").textContent(), "page1.txt · Stage (unsaved)");
  await commit("LED brightness", "50");
  assert.match(await source.inputValue(), /ledbright = \[50\]/);
  await commit("Screen brightness", "150");
  assert.doesNotMatch(await source.inputValue(), /screenbright/);
  await page.getByLabel("Battery icon").check();
  assert.match(await source.inputValue(), /display_battery = \[on\]/);

  await page.getByText("MIDI settings", { exact: true }).click();
  await commit("Page load CC", "[1][102][0]");
  assert.match(await source.inputValue(), /page_load_cc = \[1\]\[102\]\[0\]/);
  await commit("Page load CC", "");
  assert.match(await source.inputValue(), /page_load_cc = \[off\]/);
  await page.getByText("Expression pedals", { exact: true }).click();
  const exp1 = page.getByRole("group", { name: "EXP 1" });
  await exp1.getByLabel("Heel commands").fill("[1][CC][5][0]");
  await exp1.getByLabel("Heel commands").press("Tab");
  assert.match(await source.inputValue(), /exp1_heel = \[1\]\[CC\]\[5\]\[0\]/);
  assert.equal(await exp1.getByLabel("Toe CC value").inputValue(), "127");

  await commit("Page slot", "0");
  await waitText(status, "page0.txt is already open. Choose a free slot.");
  assert.equal(await page.getByLabel("Page slot").inputValue(), "1");
  await commit("Page slot", "5");
  await waitText(status, "Moved to page5.txt.");
  assert.equal(await page.getByLabel("Current page").inputValue(), "5");
  await page.getByRole("button", { name: "Undo", exact: true }).click();
  assert.equal(await page.getByLabel("Current page").inputValue(), "1");
  assert.equal(await page.getByLabel("Page slot").inputValue(), "1");

  await page.getByLabel("Captain model").selectOption("mini6");
  assert.equal(await page.getByLabel("Theme", { exact: true }).isVisible(), true);
  assert.equal(await page.getByText("Expression pedals", { exact: true }).isVisible(), false);
  await page.getByLabel("Captain model").selectOption("duo");
  assert.equal(await page.getByLabel("Theme", { exact: true }).isVisible(), false);
  await page.getByLabel("Captain model").selectOption("10s");
  assert.equal(await page.getByText("Expression pedals", { exact: true }).isVisible(), true);
}

// Diagnostics jump to their line; navigation results list each page link and open its gesture.
async function checkValidationAndNavigation(page: Page) {
  const source = page.getByLabel("Configuration text");
  const validation = page.getByRole("region", { name: "Firmware validation" });
  const navigation = page.getByRole("region", { name: "Page navigation" });
  const diagnostics = page.getByRole("list", { name: "Firmware diagnostics" });
  const links = page.getByRole("list", { name: "Page links" });
  await validation.getByRole("button", { name: "Check page" }).click();
  await waitText(validation.getByRole("status"), "Page accepted by the firmware parser.");
  assert.equal(await diagnostics.isVisible(), false);

  await page.getByText("Configuration text", { exact: true }).click();
  const text = await source.inputValue();
  const lines = text.split("\n").length;
  await source.fill(text + "bogus = [1]\nnonsense\n");
  await validation.getByRole("button", { name: "Check page" }).click();
  await waitText(validation.getByRole("status"), "1 error, 1 warning.");
  assert.equal(await source.getAttribute("aria-invalid"), "true");
  assert.deepEqual(await diagnostics.getByRole("listitem").allTextContents(), [
    "Line " + lines + "bogus Unknown setting. The firmware ignores it.",
    "Line " + (lines + 1) + "Missing equals sign. Use setting = [value].",
  ]);
  await diagnostics.getByRole("button", { name: "Line " + (lines + 1) }).click();
  assert.equal(await source.evaluate((area: HTMLTextAreaElement) =>
    area.value.slice(area.selectionStart, area.selectionEnd)), "nonsense");
  await source.fill(text);
  assert.equal(await source.getAttribute("aria-invalid"), null);
  assert.equal(await diagnostics.isVisible(), false);

  await page.getByRole("group", { name: "Pick a footswitch" }).getByRole("button", { name: "Switch 2", exact: true }).click();
  await page.getByLabel("Commands", { exact: true }).fill("[preset][value_inc]");
  await page.getByLabel("Commands", { exact: true }).press("Tab");
  await navigation.getByRole("button", { name: "Check navigation" }).click();
  await waitText(navigation.getByRole("status"), "1 link checked.");
  assert.deepEqual(await links.getByRole("listitem").allTextContents(), ["page1.txt · 2 · Press · Step 1→ page0.txt · Updated"]);
  await page.getByLabel("Current page").selectOption("0");
  await links.getByRole("button", { name: "page1.txt · 2 · Press · Step 1" }).click();
  assert.equal(await page.getByLabel("Current page").inputValue(), "1");
  const second = page.getByRole("group", { name: "Pick a footswitch" }).getByRole("button", { name: /^Switch 2/ });
  assert.equal(await second.getAttribute("aria-pressed"), "true");
  assert.equal(await second.evaluate((button) => button === document.activeElement), true);
  await page.getByRole("button", { name: "Undo", exact: true }).click();
  assert.doesNotMatch(await source.inputValue(), /value_inc/);
}

const encoder = new TextEncoder();

// Opens a setup backup holding page 3 and renames that page.
async function openStageSetup(page: Page) {
  const zip = makeZipArchive([
    { name: "OPENCP.ID", bytes: encoder.encode("OPEN1\n") },
    { name: "supersetup/page3.txt", bytes: encoder.encode(original) },
  ]);
  await page.getByRole("button", { name: "Open setup", exact: true }).click();
  const setupDialog = page.getByRole("dialog", { name: "Open setup" });
  const chooser = page.waitForEvent("filechooser");
  await setupDialog.getByRole("button", { name: "Choose backup ZIP" }).click();
  await (await chooser).setFiles({ name: "stage.zip", mimeType: "application/zip",
    buffer: Buffer.from(await zip.arrayBuffer()) });
  await setupDialog.getByText("Opened 1 page from stage.zip.").waitFor();
  await setupDialog.getByRole("button", { name: "Close", exact: true }).click();
  await rename(page, "Restored");
}

// The session survives a reload: open pages, the selected page, and the setup behind its backups.
async function checkSessionRestore(page: Page) {
  await rename(page, "Kept");
  await waitForSave(page);
  await page.reload();
  await page.getByText("Restored drafts from this browser.", { exact: true }).waitFor();
  assert.equal(await page.getByLabel("Current page").inputValue(), "1");
  assert.equal(await pageName(page).inputValue(), "Kept");

  page.once("dialog", (dialog) => dialog.accept());
  await openStageSetup(page);
  await waitForSave(page);
  await page.reload();
  await page.getByText("Restored drafts from this browser.", { exact: true }).waitFor();
  await page.getByRole("button", { name: "Open setup", exact: true }).click();
  const setupDialog = page.getByRole("dialog", { name: "Open setup" });
  await setupDialog.getByText("stage.zip · 1 setup files").waitFor();
  const download = page.waitForEvent("download");
  await setupDialog.getByRole("button", { name: "Download edited backup" }).click();
  const entries = readZipDirectory((await readFile(await (await download).path())).buffer);
  const edited = entries.find(({ name }) => name === "supersetup/page3.txt");
  assert(edited, "The edited backup is missing page3.txt.");
  assert.match(new TextDecoder().decode(await edited.read()), /page_name\s*=\s*\[Restored\]/);
}

async function downloadedNames(page: Page, start: () => Promise<void>) {
  const download = page.waitForEvent("download");
  await start();
  const file = await download;
  return [file.suggestedFilename(), ...readZipDirectory((await readFile(await file.path())).buffer).map(({ name }) => name)];
}

// Comparing a restore destination lists the writes and removals, and each download holds its files.
async function checkRestorePreview(page: Page) {
  await openStageSetup(page);
  await page.getByRole("button", { name: "Open setup", exact: true }).click();
  const setupDialog = page.getByRole("dialog", { name: "Open setup" });
  const button = (name: string) => setupDialog.getByRole("button", { name, exact: true });
  assert.deepEqual(await downloadedNames(page, () => button("Download original backup").click()),
    ["open-captain-backup.zip", "OPENCP.ID", "supersetup/page3.txt"]);
  await setupDialog.getByText("Downloaded the original setup backup.").waitFor();

  const folder = await mkdtemp(join(tmpdir(), "open-captain-"));
  try {
    const drive = join(folder, "OPENCP");
    await mkdir(join(drive, "supersetup"), { recursive: true });
    await writeFile(join(drive, "OPENCP.ID"), "OPEN1\n");
    await writeFile(join(drive, "supersetup", "page3.txt"), original);
    await writeFile(join(drive, "supersetup", "page5.txt"), updated);
    const chooser = page.waitForEvent("filechooser");
    await button("Compare restore destination").click();
    await (await chooser).setFiles(drive);
    // The editor reads the chosen files lazily, so they stay on disk until the preview shows.
    await setupDialog.getByRole("region", { name: "Restore preview" }).waitFor();
  } finally {
    await rm(folder, { recursive: true });
  }
  const preview = setupDialog.getByRole("region", { name: "Restore preview" });
  await preview.getByText("OPENCP · 0 unchanged").waitFor();
  assert.deepEqual(await preview.getByRole("listitem").allTextContents(),
    ["Replace supersetup/page3.txt", "Remove supersetup/page5.txt"]);
  await preview.getByText("Remove the listed files from OPENCP.", { exact: false }).waitFor();
  assert.deepEqual(await downloadedNames(page, () => button("Back up destination").click()),
    ["open-captain-destination-backup.zip", "OPENCP.ID", "supersetup/page3.txt", "supersetup/page5.txt"]);
  assert.deepEqual(await downloadedNames(page, () => button("Download restore files").click()),
    ["open-captain-restore.zip", "supersetup/page3.txt"]);
  await setupDialog.getByText("Downloaded the restore files.", { exact: false }).waitFor();
  await button("Close").click();
}

// Drafts from the localStorage autosave move to IndexedDB on the first visit after the update.
async function checkLegacyDrafts({ open }: TestContext) {
  const page = await open("/editor/", (page) => page.addInitScript((text) => {
    if (window.sessionStorage.getItem("seeded")) return;
    window.sessionStorage.setItem("seeded", "1");
    window.localStorage.setItem("open-captain.editor-drafts.v1", JSON.stringify({ activeSlot: 4,
      pages: [[4, { text, baseline: { text: "", slot: null }, placeholder: false }]] }));
  }, updated));
  await page.getByText("Restored drafts from this browser.", { exact: true }).waitFor();
  assert.equal(await page.getByLabel("Configuration text").inputValue(), updated);
  await waitForSave(page);
  assert.equal(await page.evaluate(() => window.localStorage.getItem("open-captain.editor-drafts.v1")), null);
}

// Opening a second tab leaves the first one saving; edits in both ask which version to keep.
async function checkTwoTabs({ open }: TestContext) {
  const first = await open("/editor/");
  await rename(first, "First");
  await waitForSave(first);
  const second = await open("/editor/");
  await second.getByText("Restored drafts from this browser.", { exact: true }).waitFor();
  await second.waitForTimeout(500);
  await rename(first, "First again");
  await first.waitForTimeout(500);
  assert.equal(await first.locator("#draft-status").textContent(), "Drafts saved in this browser.");

  await rename(second, "Second");
  const choice = second.getByRole("group", { name: "Choose a draft version" });
  await choice.waitFor();
  await choice.getByRole("button", { name: "Keep this tab's version" }).click();
  await waitForSave(second);
  assert.equal(await choice.isVisible(), false);
  await rename(first, "Third");
  first.once("dialog", (dialog) => dialog.accept());
  await first.getByRole("button", { name: "Load the other version" }).click();
  await first.getByText("Restored drafts from this browser.", { exact: true }).waitFor();
  assert.equal(await pageName(first).inputValue(), "Second");
}

// Values the pedal would cut or reject stay out of the page until they are fixed.
async function checkFieldLimits(page: Page) {
  const source = page.getByLabel("Configuration text");
  const valid = (field: Locator) => field.evaluate((input: HTMLInputElement) => input.validity.valid);
  await rename(page, "é".repeat(16));
  assert.equal(await valid(pageName(page)), false);
  assert.doesNotMatch(await source.inputValue(), /é/);
  await rename(page, "é".repeat(15));
  assert.equal(await valid(pageName(page)), true);
  assert.match(await source.inputValue(), /page_name\s*=\s*\[é{15}\]/);

  await page.getByText("MIDI settings", { exact: true }).click();
  const loadCc = page.getByLabel("Page load CC", { exact: true });
  await loadCc.fill("[17][102][0]");
  await loadCc.press("Tab");
  assert.equal(await valid(loadCc), false);
  assert.doesNotMatch(await source.inputValue(), /page_load_cc/);
}

// The simulator runs the drafts, reacts to incoming MIDI, and lists its output as plain messages.
async function checkSimulator(page: Page) {
  await page.getByText("Incoming MIDI feedback", { exact: true }).click();
  const feedback = page.getByRole("group", { name: "Feedback for the selected switch" });
  await feedback.getByLabel("Message").selectOption("ccsteps");
  await feedback.getByLabel("CC number").fill("27");
  await feedback.getByLabel("Values by step").fill("0, 64, 127");
  await feedback.getByLabel("Values by step").press("Tab");
  assert.match(await page.getByLabel("Configuration text").inputValue(), /feedback\s*=\s*\[CCSTEPS\]\[1\]\[27\]\[0\]\[64\]\[127\]/);
  await page.getByText("Preset simulator", { exact: true }).click();
  await page.getByRole("button", { name: "Run current drafts" }).click();
  await page.getByRole("group", { name: "Simulated display" }).waitFor();
  const switchOne = page.getByRole("group", { name: "Virtual footswitches" }).getByRole("button").first();
  await page.getByLabel("Incoming CC or PC (hex)").fill("B0 1B 40");
  await page.getByRole("button", { name: "Send to simulator" }).click();
  assert.equal(await switchOne.getAttribute("title"), "#00ff00 #00ff00 #00ff00");
  await switchOne.click();
  const output = page.getByRole("list", { name: "Simulated MIDI output" });
  await waitText(output, "Program Change 3");
  assert.equal(await output.getByRole("listitem").first().evaluate((item) => {
    const probe = document.createElement("i");
    probe.style.color = "var(--danger)";
    item.append(probe);
    const danger = getComputedStyle(probe).color;
    probe.remove();
    return getComputedStyle(item).color === danger;
  }), false);
}

function fakeDrive(page: Page) {
return page.addInitScript(() => {
  window.showDirectoryPicker = async () =>
    (await navigator.storage.getDirectory()).getDirectoryHandle("OPENCP", { create: true });
  window.showSaveFilePicker = async ({ suggestedName = "" } = {}) =>
    (await navigator.storage.getDirectory()).getFileHandle(suggestedName, { create: true });
  window.putFile = async (directory, name, text) => {
    const file = await directory.getFileHandle(name, { create: true });
    const stream = await file.createWritable();
    await stream.write(text);
    await stream.close();
  };
  const write = FileSystemFileHandle.prototype.createWritable;
  FileSystemFileHandle.prototype.createWritable = function (...args: Parameters<typeof write>) {
    if (window.failWrite && this.name === "page1.txt") throw new Error("Simulated drive disconnect");
    return write.apply(this, args);
  };
});
}

// Apply checks capacity, backs up, survives a failed write, and resumes with what is left.
async function checkApply({ open }: TestContext) {
  const page = await open("/editor/", fakeDrive);
await page.evaluate(async (text) => {
  const root = await window.showDirectoryPicker();
  const pages = await root.getDirectoryHandle("supersetup", { create: true });
  const tracks = await root.getDirectoryHandle("timeengine", { create: true });
  await window.putFile(root, "OPENCP.ID", "OPEN1\n");
  await window.putFile(root, "VOLUME.ID", "64\n");
  await window.putFile(pages, "PAGE0.TXT", text);
  await window.putFile(tracks, "timetrack1.txt", "x".repeat(64 * 1024 - 110));
}, original);

const chooser = page.waitForEvent("filechooser");
await page.getByRole("button", { name: "Open pages", exact: true }).click();
await (await chooser).setFiles([file("page0.txt", updated), file("page1.txt", cycle)]);
await page.getByRole("button", { name: "Apply to OPENCP", exact: true }).click();
const applyDialog = page.getByRole("dialog", { name: "Apply to OPENCP" });
const applyStatus = applyDialog.getByRole("status");
const applyChanges = applyDialog.getByRole("listitem");
const choose = applyDialog.getByRole("button", { name: "Choose OPENCP drive" });
const apply = applyDialog.getByRole("button", { name: "Back up and apply" });
await choose.click();
await waitText(applyStatus, "does not fit the 64 KiB setup drive");
assert.equal(await apply.isVisible(), false);
await page.evaluate(async () => {
  const root = await window.showDirectoryPicker();
  const tracks = await root.getDirectoryHandle("timeengine");
  await window.putFile(tracks, "timetrack1.txt", "Original recorded track");
  window.failWrite = true;
});
await choose.click();
await waitText(applyChanges, "Replace supersetup/page0.txt");
await waitText(applyChanges, "Add supersetup/page1.txt");
await apply.click();
await waitText(applyStatus, "1 of 2 pages verified. Simulated drive disconnect");
const partial = await page.evaluate(async () => {
  const root = await window.showDirectoryPicker();
  const pages = await root.getDirectoryHandle("supersetup");
  const first = await (await pages.getFileHandle("PAGE0.TXT")).getFile();
  const secondExists = await pages.getFileHandle("page1.txt").then(() => true, () => false);
  const browserStorage = await navigator.storage.getDirectory();
  const backup = await (await browserStorage.getFileHandle("open-captain-before-apply.zip")).getFile();
  return { first: await first.text(), secondExists, archive: Array.from(new Uint8Array(await backup.arrayBuffer())) };
});
assert.equal(partial.first, updated);
assert.equal(partial.secondExists, false);
const archive = Buffer.from(partial.archive);
assert(archive.includes(Buffer.from(original)) && archive.includes(Buffer.from("Original recorded track")));
assert(!archive.includes(Buffer.from("VOLUME.ID")));

await page.evaluate(() => { window.failWrite = false; });
await choose.click();
await waitText(applyChanges, "Add supersetup/page1.txt");
assert.equal(await applyChanges.count(), 1);
await apply.click();
await waitText(applyStatus, "Applied 1 page.");
await choose.click();
await waitText(applyStatus, "The open pages already match OPENCP.");
assert.equal(await applyChanges.count(), 0);
assert.equal(await page.evaluate(async () => {
  const root = await window.showDirectoryPicker();
  const pages = await root.getDirectoryHandle("supersetup");
  return (await (await pages.getFileHandle("page1.txt")).getFile()).text();
}), cycle);

}

// The lighting, feedback and page fields write the settings the firmware reads back.
async function checkSwitchLights(page: Page) {
  const source = page.getByLabel("Configuration text");
  const wrote = async (pattern: RegExp) => assert.match(await source.inputValue(), pattern);
  await page.getByLabel("LED mode").selectOption("momentary");
  await page.getByLabel("LED control").selectOption("Host only");
  await page.getByLabel("Reset on scene change").selectOption("Scene group 2");
  await wrote(/ledmode = \[momentary\]/);
  await wrote(/ledcontrol = \[host\]/);
  await wrote(/ledreset = \[select1\]/);
  await page.getByText("LED colors", { exact: true }).click();
  await page.getByLabel("Step animation").selectOption("Flash on the beat");
  await page.getByLabel("LEDs show").selectOption("Short, short, long toggles");
  await wrote(/ledanim1 = \[flash\]\[beat\]/);
  await wrote(/ledgesture = \[short\]\[short\]\[long\]/);
  assert.equal(await page.getByLabel("Step animation").inputValue(), "[flash][beat]");

  await page.getByText("More feedback sources", { exact: true }).click();
  const second = page.getByLabel("Source 2");
  await second.fill("[CC][1][22]");
  await second.press("Tab");
  assert.equal(await second.evaluate((input: HTMLInputElement) => input.validity.valid), false);
  await second.fill("[CC][1][22][0][127]");
  await second.press("Tab");
  await wrote(/feedback2 = \[CC\]\[1\]\[22\]\[0\]\[127\]/);

  await page.getByLabel("Gesture", { exact: true }).selectOption("double");
  await page.getByRole("button", { name: "+ Ramp" }).click();
  await wrote(/double1 = \[1\]\[CCRamp\]\[7\]\[0\]\[127\]\[2000\]\[reverse\]/);
  await page.getByText("MIDI settings", { exact: true }).click();
  await page.getByLabel("MIDI thru").selectOption("all");
  await page.getByLabel("Page select CCs").fill("[1][64]");
  await page.getByLabel("Page select CCs").press("Tab");
  await wrote(/midithrough = \[all\]/);
  await wrote(/page_select_cc = \[1\]\[64\]/);
  await page.getByRole("button", { name: "Check page" }).click();
  await page.getByText(/ready|valid|no errors/i).first().waitFor();
}

async function openPages(page: Page) {
  const chooser = page.waitForEvent("filechooser");
  await page.getByRole("button", { name: "Open pages", exact: true }).click();
  await (await chooser).setFiles([file("page0.txt", updated), file("page1.txt", cycle)]);
}

/** Runs a check on the two sample pages with page 1 selected. */
function onSamplePages(check: (page: Page) => Promise<void>) {
  return async ({ open }: TestContext) => {
    const page = await open("/editor/");
    await openPages(page);
    await page.getByLabel("Current page").selectOption("1");
    await check(page);
  };
}

await runBrowserTests([
  { name: "apply", run: checkApply },
  { name: "simulator", run: onSamplePages(checkSimulator) },
  { name: "switch-picker", run: onSamplePages(checkSwitchPicker) },
  { name: "switch-inspector", run: onSamplePages(checkSwitchInspector) },
  { name: "switch-lights", run: onSamplePages(checkSwitchLights) },
  { name: "page-management", run: onSamplePages(checkPageManagement) },
  { name: "page-settings", run: onSamplePages(checkPageSettings) },
  { name: "field-limits", run: onSamplePages(checkFieldLimits) },
  { name: "validation-and-navigation", run: onSamplePages(checkValidationAndNavigation) },
  { name: "session-restore", run: onSamplePages(checkSessionRestore) },
  { name: "restore-preview", run: async ({ open }) => checkRestorePreview(await open("/editor/")) },
  { name: "legacy-drafts", run: checkLegacyDrafts },
  { name: "two-tabs", run: checkTwoTabs },
]);
