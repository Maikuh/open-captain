import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { extname, join, normalize } from "node:path";
import { chromium, type Browser, type Locator, type Page, type Route } from "playwright";
import { makeZipArchive, readZipDirectory } from "../editor/lib/zip.ts";

declare global {
  interface Window {
    showDirectoryPicker(): Promise<FileSystemDirectoryHandle>;
    showSaveFilePicker(options: { suggestedName: string }): Promise<FileSystemFileHandle>;
    putFile(directory: FileSystemDirectoryHandle, name: string, text: string): Promise<void>;
    failWrite?: boolean;
  }
}

// Serves the site built by `bun run build`, so the test runs the editor as published.
const site = join(import.meta.dirname, "../build-site");
const types: Record<string, string> = {
  ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".json": "application/json",
  ".svg": "image/svg+xml", ".png": "image/png", ".woff2": "font/woff2", ".txt": "text/plain",
};

async function serveSite(route: Route) {
  const path = decodeURIComponent(new URL(route.request().url()).pathname);
  const file = normalize(join(site, path.endsWith("/") ? path + "index.html" : path));
  const type = types[extname(file)];
  if (!type || !file.startsWith(site)) return route.fulfill({ status: 404 });
  const body = await readFile(file).catch(() => null);
  return body ? route.fulfill({ contentType: type, body }) : route.fulfill({ status: 404 });
}

const original = "[GlobalSetup]\r\npage_name=[Original]\r\n";
const updated = "[GlobalSetup]\npage_name=[Updated]\n";
const cycle = "[GlobalSetup]\nledbright=[100]\n[key1]\nkeytimes=[3]\n" +
  "ledcolor1=[0xff0000]\nledcolor2=[0x00ff00]\nledcolor3=[0x0000ff]\n" +
  "short_up1=[1][PC][1][-]\nshort_up2=[1][PC][2][-]\nshort_up3=[1][PC][3][-]\n";

function file(name: string, text: string) {
  return { name, mimeType: "text/plain", buffer: Buffer.from(text) };
}

async function waitText(locator: Locator, text: string) {
  await locator.filter({ hasText: text }).first().waitFor();
}

async function openEditor(browser: Browser, errors: string[]) {
  const page = await browser.newPage();
  page.on("pageerror", (error) => errors.push(error.message));
  await page.route("https://editor.test/**", serveSite);
  return page;
}

async function waitForSave(page: Page) {
  await page.getByText("Drafts saved in this browser.", { exact: true }).waitFor();
}

// The session survives a reload: open pages, the selected page, and the setup behind its backups.
async function checkSessionRestore(page: Page) {
  await waitForSave(page);
  await page.reload();
  await page.getByText("Restored drafts from this browser.", { exact: true }).waitFor();
  assert.equal(await page.getByLabel("Current page").inputValue(), "1");
  assert.match(await page.getByLabel("Configuration text").inputValue(), /\[CCSTEPS\]\[1\]\[27\]/);

  const encoder = new TextEncoder();
  const zip = makeZipArchive([
    { name: "OPENCP.ID", bytes: encoder.encode("OPEN1\n") },
    { name: "supersetup/page3.txt", bytes: encoder.encode(original) },
  ]);
  page.once("dialog", (dialog) => dialog.accept());
  await page.getByRole("button", { name: "Open setup", exact: true }).click();
  const setupDialog = page.getByRole("dialog", { name: "Open setup" });
  const chooser = page.waitForEvent("filechooser");
  await setupDialog.getByRole("button", { name: "Choose backup ZIP" }).click();
  await (await chooser).setFiles({ name: "stage.zip", mimeType: "application/zip",
    buffer: Buffer.from(await zip.arrayBuffer()) });
  await setupDialog.getByText("Opened 1 page from stage.zip.").waitFor();
  await setupDialog.getByRole("button", { name: "Close", exact: true }).click();
  await page.getByLabel("Page name", { exact: true }).fill("Restored");
  await page.getByLabel("Page name", { exact: true }).press("Tab");
  await waitForSave(page);

  await page.reload();
  await page.getByText("Restored drafts from this browser.", { exact: true }).waitFor();
  await page.getByRole("button", { name: "Open setup", exact: true }).click();
  await setupDialog.getByText("stage.zip · 1 setup files").waitFor();
  const download = page.waitForEvent("download");
  await setupDialog.getByRole("button", { name: "Download edited backup" }).click();
  const entries = readZipDirectory((await readFile(await (await download).path())).buffer);
  const edited = entries.find(({ name }) => name === "supersetup/page3.txt");
  assert(edited, "The edited backup is missing page3.txt.");
  assert.match(new TextDecoder().decode(await edited.read()), /page_name\s*=\s*\[Restored\]/);
}

// Drafts from the localStorage autosave move to IndexedDB on the first visit after the update.
async function checkLegacyDrafts(browser: Browser, errors: string[]) {
  const page = await openEditor(browser, errors);
  await page.goto("https://editor.test/editor/");
  await page.evaluate((text) => {
    window.localStorage.setItem("open-captain.editor-drafts.v1", JSON.stringify({ activeSlot: 4,
      pages: [[4, { text, baseline: { text: "", slot: null }, placeholder: false }]] }));
    return new Promise((resolve) => { indexedDB.deleteDatabase("open-captain-editor").onsuccess = resolve; });
  }, updated);
  await page.reload();
  await page.getByText("Restored drafts from this browser.", { exact: true }).waitFor();
  assert.equal(await page.getByLabel("Configuration text").inputValue(), updated);
  await waitForSave(page);
  assert.equal(await page.evaluate(() => window.localStorage.getItem("open-captain.editor-drafts.v1")), null);
  await page.close();
}

async function main() {
  const browser = await chromium.launch();
  try {
    const errors: string[] = [];
    const page = await openEditor(browser, errors);
    await page.addInitScript(() => {
      window.showDirectoryPicker = async () =>
        (await navigator.storage.getDirectory()).getDirectoryHandle("OPENCP", { create: true });
      window.showSaveFilePicker = async ({ suggestedName }: { suggestedName: string }) =>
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
    await page.goto("https://editor.test/editor/");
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
    await waitText(applyStatus, "exceeds the 64 KiB setup drive");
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
    assert.equal(await page.evaluate(async () => {
      const root = await window.showDirectoryPicker();
      const pages = await root.getDirectoryHandle("supersetup");
      return (await (await pages.getFileHandle("page1.txt")).getFile()).text();
    }), cycle);

    await page.getByRole("button", { name: "Close", exact: true }).click();
    await page.getByLabel("Current page").selectOption("1");
    await page.getByText("Incoming MIDI feedback", { exact: true }).click();
    const feedback = page.getByRole("group", { name: "Feedback for the selected switch" });
    await feedback.getByLabel("Message").selectOption("ccsteps");
    await feedback.getByLabel("CC number").fill("27");
    await feedback.getByLabel("Values by step").fill("0, 64, 127");
    await feedback.getByLabel("Values by step").press("Tab");
    assert.match(await page.getByLabel("Configuration text").inputValue(), /feedback\s*=\s*\[CCSTEPS\]\[1\]\[27\]\[0\]\[64\]\[127\]/);
    await page.getByText("Preset simulator", { exact: true }).click();
    await page.getByRole("button", { name: "Run current drafts" }).click();
    const switchOne = page.getByRole("group", { name: "Virtual footswitches" }).getByRole("button").first();
    await switchOne.waitFor();
    await page.getByLabel("Incoming CC or PC (hex)").fill("B0 1B 40");
    await page.getByRole("button", { name: "Send to simulator" }).click();
    assert.equal(await switchOne.getAttribute("title"), "#00ff00 #00ff00 #00ff00");
    await switchOne.click();
    await waitText(page.getByRole("list", { name: "Simulated MIDI output" }), "Program Change 3");
    await checkSessionRestore(page);
    await checkLegacyDrafts(browser, errors);
    assert.deepEqual(errors, []);
    console.log("Chromium checked capacity, backup, interrupted apply, retry, simulated host feedback, " +
      "session restore, and draft migration.");
  } finally {
    await browser.close();
  }
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
