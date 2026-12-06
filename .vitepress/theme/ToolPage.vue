<script>
import editorHtml from "../../editor/index.html?raw";
import monitorHtml from "../../editor/midi-monitor.html?raw";
import models from "../../editor/models.js?url";
import validatorWasm from "../../editor/validator-wasm.js?url";
import validator from "../../editor/validator.js?url";
import pageText from "../../editor/page-text.js?url";
import zip from "../../editor/zip.js?url";
import midiMessages from "../../editor/midi-messages.js?url";
import editor from "../../editor/editor.js?url";
import midiLearn from "../../editor/midi-learn.js?url";
import setup from "../../editor/setup.js?url";
import monitor from "../../editor/midi-monitor.js?url";
import "../../editor/editor.css";
import "../../editor/midi-monitor.css";

const tools = {
  editor: {
    html: editorHtml,
    scripts: [models, validatorWasm, validator, pageText, zip, midiMessages, editor, midiLearn, setup],
    start: (root, monitorUrl) => window.mountPresetEditor(root, monitorUrl),
  },
  monitor: {
    html: monitorHtml,
    scripts: [models, midiMessages, monitor],
    start: (root) => window.mountMidiMonitor(root, window.location.hash),
  },
};

// Keep the tool DOM and its listeners when the docs router changes pages.
const workspaces = new Map();
const scripts = new Map();

function loadScript(url) {
  if (!scripts.has(url)) {
    scripts.set(url, new Promise((resolve, reject) => {
      const script = document.createElement("script");
      script.src = url;
      script.onload = resolve;
      script.onerror = () => {
        scripts.delete(url);
        script.remove();
        reject(new Error("Could not load " + url));
      };
      document.head.append(script);
    }));
  }
  return scripts.get(url);
}

function openWorkspace(kind, monitorUrl) {
  if (!workspaces.has(kind)) {
    const task = async () => {
      const tool = tools[kind];
      const template = new DOMParser().parseFromString(tool.html, "text/html");
      template.body.querySelector("[data-standalone]")?.remove();
      const root = document.createElement("div");
      root.className = template.body.className;
      root.append(...template.body.childNodes);
      if (kind === "editor") root.querySelector("#test-switch").href = monitorUrl;
      for (const url of tool.scripts) await loadScript(url);
      root.tool = tool.start(root, monitorUrl);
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
