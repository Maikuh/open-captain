import { chromium, type Browser, type BrowserContext, type BrowserContextOptions, type Locator, type Page } from "playwright";
import { serveSite, siteOrigin } from "./site-server.ts";

export interface TestContext {
  context: BrowserContext;
  /** Opens a page of the built site and fails the test on uncaught page errors. */
  open(path: string, prepare?: (page: Page) => Promise<unknown>): Promise<Page>;
}

export interface BrowserTest {
  name: string;
  options?: BrowserContextOptions;
  run(test: TestContext): Promise<void>;
}

async function runTest(browser: Browser, { options, run }: BrowserTest) {
  const context = await browser.newContext(options);
  const errors: string[] = [];
  try {
    await context.route(siteOrigin + "/**", serveSite);
    await run({ context, async open(path, prepare) {
      const page = await context.newPage();
      page.on("pageerror", (error) => errors.push(error.message));
      await prepare?.(page);
      await page.goto(siteOrigin + path);
      return page;
    } });
    if (errors.length) throw new Error("Page errors: " + errors.join("; "));
  } finally {
    await context.close();
  }
}

/** Runs every test in its own browser context, so one failure does not hide the others.
    Name one or more tests on the command line to run only those. */
export async function runBrowserTests(tests: BrowserTest[]) {
  const wanted = process.argv.slice(2);
  const unknown = wanted.filter((name) => !tests.some((test) => test.name === name));
  if (unknown.length) throw new Error("Unknown tests: " + unknown.join(", "));
  const selected = wanted.length ? tests.filter(({ name }) => wanted.includes(name)) : tests;
  const browser = await chromium.launch();
  try {
    for (const test of selected) {
      try {
        await runTest(browser, test);
        console.log("ok   " + test.name);
      } catch (error) {
        console.error("FAIL " + test.name);
        console.error(error);
        process.exitCode = 1;
      }
    }
  } finally {
    await browser.close();
  }
}

export async function waitText(locator: Locator, text: string) {
  await locator.filter({ hasText: text }).first().waitFor();
}
