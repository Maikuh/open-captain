import { copyFile, glob, mkdir } from "node:fs/promises";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

// Repository files the docs link to directly, served at the same path as in the repo.
export function copyStaticFiles(patterns) {
  return {
    name: "open-captain:copy-static-files",
    hooks: {
      "astro:build:done": async ({ dir }) => {
        const outDir = fileURLToPath(dir);
        for (const pattern of patterns) {
          for await (const file of glob(pattern)) {
            const output = join(outDir, file);
            await mkdir(dirname(output), { recursive: true });
            await copyFile(file, output);
          }
        }
      },
    },
  };
}
