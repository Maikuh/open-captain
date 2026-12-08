import { defineConfig } from "astro/config";
import starlight from "@astrojs/starlight";
import svelte from "@astrojs/svelte";
import { satteri } from "@astrojs/markdown-satteri";
import { copyStaticFiles } from "./site/plugins/copy-static-files.mjs";
import { legacyRedirects } from "./site/plugins/legacy-redirects.mjs";
import { siteLinks } from "./site/plugins/site-links.mjs";

const basePath = (process.env.CAPTAIN_SITE_BASE ?? "").replace(/^\/+|\/+$/g, "");
const siteUrl = process.env.CAPTAIN_SITE_URL;
const repository = (process.env.CAPTAIN_REPOSITORY_URL || "https://github.com/Maikuh/open-captain").replace(/\/$/, "");
const docs = {
  "getting-started": "Installation",
  features: "Features",
  compatibility: "Compatibility",
  supermode: "SuperMode",
  "midi-reference": "MIDI quick reference",
  examples: "Example presets",
  "gold-radio": "Wireless MIDI",
  recovery: "Recovery and stock FW5",
};

// VitePress published /docs/<page>.html; keep those links working.
const redirects = Object.fromEntries(Object.keys(docs).map((page) => [`/docs/${page}.html`, `/docs/${page}/`]));

export default defineConfig({
  site: siteUrl ? new URL(siteUrl).origin : undefined,
  base: basePath ? `/${basePath}/` : "/",
  srcDir: "./site",
  outDir: "./build-site",
  trailingSlash: "always",
  prefetch: { prefetchAll: true },
  markdown: { processor: satteri({ hastPlugins: [siteLinks] }) },
  integrations: [
    starlight({
      title: "Open Captain",
      description: "Open-source firmware and MIDI tools for the ten-switch PaintAudio MIDI Captain.",
      favicon: "/favicon.png",
      social: [{ icon: "github", label: "GitHub", href: repository }],
      customCss: ["./editor/captain-face.css", "./site/styles/theme.css"],
      components: {
        Header: "./site/components/Header.astro",
        SiteTitle: "./site/components/SiteTitle.astro",
        Footer: "./site/components/Footer.astro",
      },
      sidebar: [
        {
          label: "Using Open Captain",
          items: Object.entries(docs).map(([page, label]) => ({ slug: `docs/${page}`, label })),
        },
        {
          label: "Tools",
          items: [
            { label: "Preset editor", link: "/editor/" },
            { label: "MIDI monitor", link: "/monitor/" },
            { label: "Releases", link: `${repository}/releases` },
          ],
        },
      ],
    }),
    svelte(),
    legacyRedirects(redirects),
    copyStaticFiles(["LICENSE", "editor/validator-notices.txt", "examples/**/*.txt"]),
  ],
});
