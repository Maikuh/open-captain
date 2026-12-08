<script>
import editorHtml from "../../editor/index.html?raw";
import monitorHtml from "../../editor/midi-monitor.html?raw";
import "../../editor/editor.css";
import "../../editor/midi-monitor.css";

const tools = {
  editor: {
    html: editorHtml,
    start: async (root, monitorUrl) => (await import("../../editor/editor.js")).mountPresetEditor(root, monitorUrl),
  },
  monitor: {
    html: monitorHtml,
    start: async (root) => (await import("../../editor/midi-monitor.js")).mountMidiMonitor(root, window.location.hash),
  },
};

// Keep the tool DOM and its listeners when the docs router changes pages.
const workspaces = new Map();

function openWorkspace(kind, monitorUrl) {
  if (!workspaces.has(kind)) {
    const task = async () => {
      const tool = tools[kind];
      const template = new DOMParser().parseFromString(tool.html, "text/html");
      const root = document.createElement("div");
      root.className = template.body.className;
      root.append(...template.body.childNodes);
      if (kind === "editor") root.querySelector("#test-switch").href = monitorUrl;
      root.tool = await tool.start(root, monitorUrl);
      return root;
    };
    workspaces.set(kind, task().catch((error) => {
      workspaces.delete(kind);
      throw error;
    }));
  }
  return workspaces.get(kind);
}
</script>

<script setup>
import { onBeforeUnmount, onMounted, ref } from "vue";
import { withBase } from "vitepress";

const props = defineProps({
  kind: { type: String, required: true },
  title: { type: String, required: true },
});
const host = ref(null);
const ready = ref(false);
const failed = ref(false);
let workspace;

onMounted(async () => {
  try {
    workspace = await openWorkspace(props.kind, withBase("/monitor/"));
    if (!host.value) return;
    host.value.append(workspace);
    // The router changes pages without a hashchange, so reapply test links on every visit.
    if (props.kind === "monitor") workspace.tool?.applyTest(window.location.hash);
    ready.value = true;
  } catch (error) {
    console.error(error);
    failed.value = true;
  }
});

onBeforeUnmount(() => {
  if (workspace?.parentElement !== host.value) return;
  for (const dialog of workspace.querySelectorAll("dialog[open]")) dialog.close();
});
</script>

<template>
  <div ref="host" class="tool-host">
    <main v-if="!ready" class="tool-loading">
      <h1>{{ title }}</h1>
      <p role="status">{{ failed ? "Could not load this tool. Reload the page to try again." : "Loading…" }}</p>
    </main>
  </div>
</template>
