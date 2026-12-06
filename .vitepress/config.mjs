import { copyFile, mkdir } from "node:fs/promises";
import { globSync } from "node:fs";
import { dirname, join } from "node:path";
import { defineConfig } from "vitepress";

const basePath = (process.env.CAPTAIN_SITE_BASE ?? "").replace(/^\/+|\/+$/g, "");
const base = basePath ? "/" + basePath + "/" : "/";
const repository = (process.env.CAPTAIN_REPOSITORY_URL || "https://github.com/Maikuh/open-captain").replace(/\/$/, "");
const staticFiles = [
  "LICENSE", "editor/validator-notices.txt",
  ...globSync("examples/**/*.txt"),
];

const siteLinks = {
  "../editor/index.html": "/editor/",
  "../editor/midi-monitor.html": "/monitor/",
};

export default defineConfig({
  title: "Open Captain",
  description: "Open-source firmware and MIDI tools for the ten-switch PaintAudio MIDI Captain.",
  base,
  head: [["link", { rel: "icon", type: "image/png", href: base + "favicon.png" }]],
  cleanUrls: false,
  outDir: "build-site",
  srcExclude: [
    "README.md", "ROADMAP.md", "THIRD_PARTY_NOTICES.md", "engineering/**", "third_party/**",
    "build*/**", "pico-sdk/**",
  ],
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
        if (/^(?:\.\.\/)?examples\/.+\.txt$/.test(href)) {
          token.attrSet("download", "");
        }
        return renderLink(tokens, index, options, env, renderer);
      };
    },
  },
  themeConfig: {
    nav: [
      { text: "Docs", link: "/docs/getting-started", activeMatch: "^/docs/" },
      { text: "Editor", link: "/editor/", activeMatch: "^/editor/" },
      { text: "MIDI Monitor", link: "/monitor/", activeMatch: "^/monitor/" },
      { text: "Releases", link: repository + "/releases" },
    ],
    sidebar: [
      {
        text: "Using Open Captain",
        items: [
          { text: "Installation", link: "/docs/getting-started" },
          { text: "Features", link: "/docs/features" },
          { text: "Compatibility", link: "/docs/compatibility" },
          { text: "SuperMode", link: "/docs/supermode" },
          { text: "MIDI quick reference", link: "/docs/midi-reference" },
          { text: "Example presets", link: "/docs/examples" },
          { text: "Wireless MIDI", link: "/docs/gold-radio" },
          { text: "Recovery and stock FW5", link: "/docs/recovery" },
        ],
      },
    ],
    search: { provider: "local" },
    socialLinks: [{ icon: "github", link: repository }],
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
