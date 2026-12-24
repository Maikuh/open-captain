// MCP server over stdio for reading, editing, and simulating SuperMode pages from an AI client.
// It never touches files: pages come in as text, and edits go back as a diff for the user to accept.
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { createInterface } from "node:readline";
import { captainModels } from "../editor/lib/models.ts";
import { describePreset, findModel, guideSections, proposeEdit, simulatePreset, simulationGestures,
  type SettingChange, type SimulationStep } from "../editor/lib/preset-tools.ts";
import { captainValidator, type Validator } from "../editor/lib/validator.ts";

type Arguments = Record<string, unknown>;
interface Tool {
  description: string;
  properties: Record<string, object>;
  required?: string[];
  run(validate: Validator, args: Arguments): unknown;
}

const protocolVersions = ["2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"];
const docs = join(import.meta.dirname, "../site/content/docs/docs");
const guide = guideSections(["supermode.md", "midi-reference.md"].map((name) => readFileSync(join(docs, name), "utf8")).join("\n"));
const text = { type: "string", description: "The complete text of a pageN.txt file." };
const model = { type: "string", enum: captainModels.models.map(({ id }) => id), description: "Pedal model. Defaults to 10s." };

const tools: Record<string, Tool> = {
  preset_syntax: {
    description: "Look up the page syntax and features. Call without a section to list the sections. Read the relevant ones before proposing an edit.",
    properties: { section: { type: "string", description: "A section title from the list." } },
    run: (_, { section }) => {
      if (section === undefined) return [...guide.keys()].join("\n");
      const found = guide.get(String(section));
      if (!found) throw new Error("Unknown section. Call preset_syntax without a section for the list.");
      return found;
    },
  },
  read_preset: {
    description: "Parse a page with the firmware's parser and return its settings, switches, and any errors.",
    properties: { text }, required: ["text"],
    run: (validate, args) => describePreset(validate, String(args.text)),
  },
  propose_edit: {
    description: "Change settings in a page and check the result with the firmware's parser. Returns the new text and a diff. " +
      "Show the user the diff and get their approval before saving the text. Do not save a result with valid set to false.",
    properties: {
      text,
      changes: { type: "array", items: { type: "object", required: ["section", "setting", "value"], properties: {
        section: { type: "string", description: "globalsetup, key1 to key5, or keyA to keyE." },
        setting: { type: "string", description: "Setting name, such as short_dw1, ledcolor1, or keytimes." },
        value: { type: "string", description: "Bracketed value, such as [1][CC][80][127]. Empty text removes the setting." },
      } } },
    },
    required: ["text", "changes"],
    run: (validate, args) => {
      if (!Array.isArray(args.changes)) throw new Error("changes must be a list.");
      return proposeEdit(validate, String(args.text), args.changes.map((change: Partial<SettingChange>) => ({
        section: String(change?.section), setting: String(change?.setting), value: String(change?.value ?? "") })));
    },
  },
  simulate_preset: {
    description: "Run a page in the firmware simulator and return the MIDI it sends, the ring colors, and the display after each step. Use it to confirm that an edit does what the user asked.",
    properties: {
      text, model,
      steps: { type: "array", description: "Steps to run in order. Each has a switch with a gesture, MIDI to receive, or a wait.",
        items: { type: "object", properties: {
          switch: { type: "string", description: "Switch label: 1 to 5 or A to E." },
          gesture: { type: "string", enum: simulationGestures },
          receive: { type: "string", description: "One MIDI message as hex bytes, such as B0 14 40." },
          wait: { type: "number", description: "Milliseconds to let pass." },
        } } },
    },
    required: ["text", "steps"],
    run: (validate, args) => {
      if (!Array.isArray(args.steps) || args.steps.length > 100) throw new Error("steps must be a list of up to 100 steps.");
      return simulatePreset(validate, String(args.text), findModel(args.model as string | undefined), args.steps as SimulationStep[]);
    },
  },
};

class RpcError extends Error {
  code: number;
  constructor(code: number, message: string) {
    super(message);
    this.code = code;
  }
}

async function handle(method: string, params: Arguments) {
  switch (method) {
    case "initialize": return {
      protocolVersion: protocolVersions.find((version) => version === params.protocolVersion) ?? protocolVersions[0],
      capabilities: { tools: {} }, serverInfo: { name: "open-captain-presets", version: "1.0.0" },
      instructions: "Edits Open Captain SuperMode pages. Read the page and the syntax you need, propose an edit, simulate it, then show the diff before saving.",
    };
    case "ping": return {};
    case "tools/list": return { tools: Object.entries(tools).map(([name, { description, properties, required = [] }]) => ({
      name, description, inputSchema: { type: "object", properties, required }, annotations: { readOnlyHint: true, openWorldHint: false } })) };
    case "tools/call": {
      const tool = Object.hasOwn(tools, String(params.name)) ? tools[String(params.name)] : undefined;
      if (!tool) throw new RpcError(-32602, "Unknown tool: " + params.name);
      const args = (params.arguments ?? {}) as Arguments;
      const missing = (tool.required ?? []).filter((name) => args[name] === undefined);
      try {
        if (missing.length) throw new Error("Missing " + missing.join(", ") + ".");
        const validate = await captainValidator;
        if (!validate) throw new Error("The firmware parser could not load.");
        const result = tool.run(validate, args);
        return { content: [{ type: "text", text: typeof result === "string" ? result : JSON.stringify(result, null, 1) }], isError: false };
      } catch (error) {
        return { content: [{ type: "text", text: (error as Error).message }], isError: true };
      }
    }
    default: throw new RpcError(-32601, "Method not found: " + method);
  }
}

const send = (message: object) => process.stdout.write(JSON.stringify({ jsonrpc: "2.0", ...message }) + "\n");

for await (const line of createInterface({ input: process.stdin })) {
  if (!line.trim()) continue;
  let request: { id?: string | number; method?: unknown; params?: Arguments } | null;
  try {
    request = JSON.parse(line);
  } catch {
    send({ id: null, error: { code: -32700, message: "Parse error" } });
    continue;
  }
  if (typeof request?.method !== "string") {
    send({ id: request?.id ?? null, error: { code: -32600, message: "Invalid request" } });
    continue;
  }
  // Notifications have no id and get no reply.
  if (request.id === undefined) continue;
  try {
    send({ id: request.id, result: await handle(request.method, request.params ?? {}) });
  } catch (error) {
    send({ id: request.id, error: { code: error instanceof RpcError ? error.code : -32603, message: (error as Error).message } });
  }
}
