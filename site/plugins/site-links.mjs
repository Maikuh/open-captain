import { posix } from "node:path";
import { fileURLToPath } from "node:url";
import { defineHastPlugin } from "satteri";

// Docs link to other pages as `recovery.md` and to site files as `/examples/...`. Both become
// links relative to the page, so they work under any base path.
const contentRoot = fileURLToPath(new URL("../content/docs/", import.meta.url));

function routeOf(entry) {
  const slug = entry.replace(/\.mdx?$/, "").replace(/(^|\/)index$/, "");
  return slug ? slug + "/" : "";
}

export const siteLinks = defineHastPlugin({
  name: "open-captain-site-links",
  element: {
    filter: ["a"],
    visit(node, ctx) {
      const href = node.properties.href;
      const file = ctx.fileURL && fileURLToPath(ctx.fileURL);
      if (typeof href !== "string" || !file?.startsWith(contentRoot)) return;
      if (/^(?:[a-z]+:|\/\/|#)/i.test(href)) return;

      const entry = file.slice(contentRoot.length).replaceAll("\\", "/");
      const [, path, suffix] = /^([^#?]*)(.*)$/.exec(href);
      const resolved = path.startsWith("/") ? path.slice(1) : posix.normalize(posix.join(posix.dirname(entry), path));
      const target = /\.mdx?$/.test(resolved) ? routeOf(resolved) : resolved;
      const depth = routeOf(entry).split("/").length - 1;
      ctx.setProperty(node, "href", ("../".repeat(depth) + target || "./") + suffix);
      if (/^examples\/.+\.txt$/.test(target)) ctx.setProperty(node, "download", "");
    },
  },
});
