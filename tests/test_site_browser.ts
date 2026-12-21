import assert from "node:assert/strict";
import { runBrowserTests, type TestContext } from "./browser.ts";

const phone = { viewport: { width: 375, height: 812 } };

// Pages without a sidebar still need a way to the rest of the site on a phone.
async function checkMobileMenu({ open }: TestContext) {
  for (const path of ["/", "/editor/", "/monitor/"]) {
    const page = await open(path);
    const navigation = page.getByRole("navigation", { name: "Main" });
    const menu = page.locator("summary[aria-label=Menu]");
    assert.equal(await navigation.isVisible(), false, path);
    await menu.click();
    await navigation.getByRole("link", { name: "Docs" }).waitFor();
    const theme = await page.evaluate(() => document.documentElement.dataset.theme);
    await page.getByRole("button", { name: /^Switch to .* theme$/ }).click();
    assert.notEqual(await page.evaluate(() => document.documentElement.dataset.theme), theme, path);
    await page.keyboard.press("Escape");
    assert.equal(await navigation.isVisible(), false, path);
    assert.equal(await menu.evaluate((summary) => summary === document.activeElement), true, path);
    await menu.click();
    // The footer has no links, so this click cannot leave the page.
    await page.locator("footer").last().click({ position: { x: 2, y: 2 } });
    assert.equal(await navigation.isVisible(), false, path);
    assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= window.innerWidth), true, path);
    await page.close();
  }
}

async function checkSidebarPages({ open }: TestContext) {
  const page = await open("/docs/features/");
  assert.equal(await page.locator("summary[aria-label=Menu]").count(), 0);
  await page.getByRole("button", { name: "Menu" }).click();
  await page.getByRole("link", { name: "Preset editor", exact: true }).waitFor();
}

async function checkDesktop({ open }: TestContext) {
  const page = await open("/editor/");
  await page.getByRole("navigation", { name: "Main" }).getByRole("link", { name: "MIDI Monitor" }).waitFor();
  assert.equal(await page.locator("summary[aria-label=Menu]").isVisible(), false);
}

await runBrowserTests([
  { name: "mobile-menu", options: phone, run: checkMobileMenu },
  { name: "mobile-sidebar", options: phone, run: checkSidebarPages },
  { name: "desktop-navigation", run: checkDesktop },
]);
