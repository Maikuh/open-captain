import { copyFile, mkdir } from "node:fs/promises";
import { globSync } from "node:fs";
import { dirname, join } from "node:path";
import { defineConfig } from "vitepress";

const basePath = (process.env.CAPTAIN_SITE_BASE ?? "").replace(/^\/+|\/+$/g, "");
const base = basePath ? "/" + basePath + "/" : "/";
const repository = process.env.CAPTAIN_REPOSITORY_URL?.replace(/\/$/, "");
const staticFiles = [
  "LICENSE", "editor/validator-notices.txt",
  ...globSync("examples/**/*.txt"),
];

const siteLinks = {
  "../editor/index.html": "/editor/",
  "../editor/midi-monitor.html": "/monitor/",
  "examples/": "/docs/examples.md",
};

export default defineConfig({
  title: "Open Captain",
  description: "Open-source firmware and MIDI tools for the ten-switch PaintAudio MIDI Captain.",
  base,
  head: [["link", { rel: "icon", type: "image/png", href: base + "favicon.png" }]],
  cleanUrls: false,
  outDir: "build-site",
  srcExclude: ["build*/**", "pico-sdk/**"],
  rewrites: {
    "docs/index.md": "index.md",
    "docs/editor/index.md": "editor/index.md",
    "docs/monitor/index.md": "monitor/index.md",
  },
  markdown: {
    config(markdown) {
      const renderLink = markdown.renderer.rules.link_open;
      markdown.renderer.rules.link_open = (tokens, index, options, env, renderer) => {
        const token = tokens[index];
        const href = token.attrGet("href");
        if (Object.hasOwn(siteLinks, href)) token.attrSet("href", siteLinks[href]);
        if (href === "LICENSE" || /^(?:\.\.\/)?examples\/.+\.txt$/.test(href)) {
          token.attrSet("download", "");
        }
        return renderLink(tokens, index, options, env, renderer);
      };
    },
  },
  themeConfig: {
    nav: [
      { text: "Docs", link: "/docs/getting-started", activeMatch: "^/(docs/|README|ROADMAP|TODO)" },
      { text: "Editor", link: "/editor/", activeMatch: "^/editor/" },
      { text: "MIDI Monitor", link: "/monitor/", activeMatch: "^/monitor/" },
      ...(repository ? [{ text: "Releases", link: repository + "/releases" }] : []),
    ],
    sidebar: [
      {
        text: "Using Open Captain",
        items: [
          { text: "Installation", link: "/docs/getting-started" },
          { text: "SuperMode", link: "/docs/supermode" },
          { text: "Example presets", link: "/docs/examples" },
          { text: "Wireless MIDI", link: "/docs/gold-radio" },
          { text: "Recovery and stock FW5", link: "/docs/recovery" },
        ],
      },
      {
        text: "Project",
        items: [
          { text: "Compatibility", link: "/docs/compatibility" },
          { text: "Build from source", link: "/README#build-from-source" },
          { text: "Roadmap", link: "/ROADMAP" },
        ],
      },
    ],
    search: { provider: "local" },
    ...(repository ? { socialLinks: [{ icon: "github", link: repository }] } : {}),
    footer: { message: "Open Captain is independent of PaintAudio. MIT licensed." },
  },
  vite: {
    build: { assetsInlineLimit: 0 },
  },
  async buildEnd({ root, outDir }) {
    await Promise.all(staticFiles.map(async (file) => {
      const output = join(outDir, file);
      await mkdir(dirname(output), { recursive: true });
      await copyFile(join(root, file), output);
    }));
  },
});
