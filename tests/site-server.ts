import { readFile } from "node:fs/promises";
import { extname, join, normalize } from "node:path";
import type { Route } from "playwright";

// Serves the site built by `bun run build`, so browser tests run the tools as published.
const site = join(import.meta.dirname, "../build-site");
const types: Record<string, string> = {
  ".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".json": "application/json",
  ".svg": "image/svg+xml", ".png": "image/png", ".woff2": "font/woff2", ".txt": "text/plain",
};

export const siteOrigin = "https://editor.test";

export async function serveSite(route: Route) {
  const path = decodeURIComponent(new URL(route.request().url()).pathname);
  const file = normalize(join(site, path.endsWith("/") ? path + "index.html" : path));
  const type = types[extname(file)];
  if (!type || !file.startsWith(site)) return route.fulfill({ status: 404 });
  const body = await readFile(file).catch(() => null);
  return body ? route.fulfill({ contentType: type, body }) : route.fulfill({ status: 404 });
}
