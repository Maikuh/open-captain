const assert = require("node:assert/strict");
const { readFile } = require("node:fs/promises");
const { join } = require("node:path");
const { chromium } = require("playwright");

const editor = join(__dirname, "../editor");
async function serveEditor(route) {
  const path = new URL(route.request().url()).pathname;
  const file = path === "/" ? "index.html" : path.slice(1);
  const type = { html: "text/html", js: "text/javascript", css: "text/css" }[file.split(".").at(-1)];
  if (!type || !/^[\w.-]+$/.test(file)) return route.fulfill({ status: 404 });
  const body = await readFile(join(editor, file)).catch(() => null);
  return body ? route.fulfill({ contentType: type, body }) : route.fulfill({ status: 404 });
}

const original = "[GlobalSetup]\r\npage_name=[Original]\r\n";
const updated = "[GlobalSetup]\npage_name=[Updated]\n";
const cycle = "[GlobalSetup]\nledbright=[100]\n[key1]\nkeytimes=[3]\n" +
  "ledcolor1=[0xff0000]\nledcolor2=[0x00ff00]\nledcolor3=[0x0000ff]\n" +
  "short_up1=[1][PC][1][-]\nshort_up2=[1][PC][2][-]\nshort_up3=[1][PC][3][-]\n";

function file(name, text) {
  return { name, mimeType: "text/plain", buffer: Buffer.from(text) };
}

async function waitText(page, selector, text) {
  await page.locator(selector).filter({ hasText: text }).waitFor();
}

async function main() {
  const browser = await chromium.launch();
  try {
    const page = await browser.newPage();
    const errors = [];
    page.on("pageerror", (error) => errors.push(error.message));
    await page.route("https://editor.test/**", serveEditor);
    await page.addInitScript(() => {
      window.showDirectoryPicker = async () =>
        (await navigator.storage.getDirectory()).getDirectoryHandle("OPENCP", { create: true });
      window.showSaveFilePicker = async ({ suggestedName }) =>
        (await navigator.storage.getDirectory()).getFileHandle(suggestedName, { create: true });
      window.putFile = async (directory, name, text) => {
        const file = await directory.getFileHandle(name, { create: true });
        const stream = await file.createWritable();
        await stream.write(text);
        await stream.close();
      };
      const write = FileSystemFileHandle.prototype.createWritable;
      FileSystemFileHandle.prototype.createWritable = function (...args) {
        if (window.failWrite && this.name === "page1.txt") throw new Error("Simulated drive disconnect");
        return write.apply(this, args);
      };
    });
    await page.goto("https://editor.test/");
    await page.evaluate(async (text) => {
      const root = await window.showDirectoryPicker();
      const pages = await root.getDirectoryHandle("supersetup", { create: true });
      const tracks = await root.getDirectoryHandle("timeengine", { create: true });
      await window.putFile(root, "OPENCP.ID", "OPEN1\n");
      await window.putFile(root, "VOLUME.ID", "64\n");
      await window.putFile(pages, "PAGE0.TXT", text);
      await window.putFile(tracks, "timetrack1.txt", "x".repeat(64 * 1024 - 110));
    }, original);

    await page.locator("#page-file").setInputFiles([file("page0.txt", updated), file("page1.txt", cycle)]);
    await page.getByRole("button", { name: "Apply to OPENCP", exact: true }).click();
    const choose = page.getByRole("button", { name: "Choose OPENCP drive" });
    const apply = page.getByRole("button", { name: "Back up and apply" });
    await choose.click();
    await waitText(page, "#apply-status", "exceeds the 64 KiB setup drive");
    assert.equal(await apply.isVisible(), false);
    await page.evaluate(async () => {
      const root = await window.showDirectoryPicker();
      const tracks = await root.getDirectoryHandle("timeengine");
      await window.putFile(tracks, "timetrack1.txt", "Original recorded track");
      window.failWrite = true;
    });
    await choose.click();
    await waitText(page, "#apply-changes", "Replace supersetup/page0.txt");
    await waitText(page, "#apply-changes", "Add supersetup/page1.txt");
    await apply.click();
    await waitText(page, "#apply-status", "1 of 2 pages verified. Simulated drive disconnect");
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
    await waitText(page, "#apply-changes", "Add supersetup/page1.txt");
    assert.equal(await page.locator("#apply-changes li").count(), 1);
    await apply.click();
    await waitText(page, "#apply-status", "Applied 1 page.");
    assert.equal(await page.evaluate(async () => {
      const root = await window.showDirectoryPicker();
      const pages = await root.getDirectoryHandle("supersetup");
      return (await (await pages.getFileHandle("page1.txt")).getFile()).text();
    }), cycle);

    await page.getByRole("button", { name: "Close", exact: true }).click();
    await page.locator("#page-picker").selectOption("1");
    await page.getByText("Incoming MIDI feedback", { exact: true }).click();
    await page.locator("#feedback-kind").selectOption("ccsteps");
    await page.locator("#feedback-number").fill("27");
    await page.locator("#feedback-steps").fill("0, 64, 127");
    await page.locator("#feedback-steps").press("Tab");
    assert.match(await page.locator("#source").inputValue(), /feedback\s*=\s*\[CCSTEPS\]\[1\]\[27\]\[0\]\[64\]\[127\]/);
    await page.getByText("Preset simulator", { exact: true }).click();
    await page.getByRole("button", { name: "Run current drafts" }).click();
    const switchOne = page.locator("#simulator-switches button").first();
    await switchOne.waitFor();
    await page.getByLabel("Incoming CC or PC (hex)").fill("B0 1B 40");
    await page.getByRole("button", { name: "Send to simulator" }).click();
    assert.equal(await switchOne.getAttribute("title"), "#00ff00 #00ff00 #00ff00");
    await switchOne.click();
    await waitText(page, "#simulator-midi", "Program Change 3");
    assert.deepEqual(errors, []);
    console.log("Chromium checked capacity, backup, interrupted apply, retry, and simulated host feedback.");
  } finally {
    await browser.close();
  }
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
