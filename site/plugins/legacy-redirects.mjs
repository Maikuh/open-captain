import { mkdir, writeFile } from "node:fs/promises";
import { dirname, join, posix } from "node:path";
import { fileURLToPath } from "node:url";

// Astro writes redirects as <from>/index.html, but GitHub Pages serves /docs/x.html only from a
// file of that name. Write the files directly, with targets relative to them so any base works.
export function legacyRedirects(redirects) {
  return {
    name: "open-captain:legacy-redirects",
    hooks: {
      "astro:build:done": async ({ dir }) => {
        const outDir = fileURLToPath(dir);
        for (const [from, to] of Object.entries(redirects)) {
          const target = posix.relative(posix.dirname(from), to) + "/";
          const html = `<!doctype html><meta charset="utf-8"><title>Redirecting…</title>` +
            `<meta http-equiv="refresh" content="0;url=${target}"><link rel="canonical" href="${target}">` +
            `<a href="${target}">Moved to ${target}</a>`;
          const output = join(outDir, from);
          await mkdir(dirname(output), { recursive: true });
          await writeFile(output, html);
        }
      },
    },
  };
}
