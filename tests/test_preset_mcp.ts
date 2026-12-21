import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { join } from "node:path";
import { createInterface } from "node:readline";
import { lineDiff } from "../editor/lib/preset-tools.ts";

assert.equal(lineDiff("a\nb", "a\nb"), "");
assert.equal(lineDiff("a\nb\nc", "a\nx\nc"), "@@ -1,3 +1,3 @@\n a\n-b\n+x\n c");
const long = Array.from({ length: 20 }, (_, index) => "line " + index);
assert.equal(lineDiff(long.join("\n"), long.with(1, "first").with(18, "last").join("\n")).match(/^@@/gm)?.length, 2);

const server = spawn(process.execPath, [join(import.meta.dirname, "../scripts/preset-mcp.ts")], { stdio: ["pipe", "pipe", "inherit"] });
const replies = createInterface({ input: server.stdout })[Symbol.asyncIterator]();
let id = 0;
async function raw(line: string) {
  server.stdin.write(line + "\n");
  return JSON.parse((await replies.next()).value!);
}
const request = (method: string, params?: object) => raw(JSON.stringify({ jsonrpc: "2.0", id: ++id, method, params }));
async function call(name: string, args: object) {
  const { result } = await request("tools/call", { name, arguments: args });
  const [{ text }] = result.content;
  return { error: result.isError as boolean, text: text as string, get json() { return JSON.parse(text); } };
}

try {
  // Newer clients probe for the stateless protocol first and fall back on any other error.
  assert.equal((await request("server/discover")).error.code, -32601);
  assert.equal((await request("initialize", { protocolVersion: "2025-06-18" })).result.protocolVersion, "2025-06-18");
  assert.equal((await request("initialize", { protocolVersion: "1999-01-01" })).result.protocolVersion, "2025-11-25");
  server.stdin.write(JSON.stringify({ jsonrpc: "2.0", method: "notifications/initialized" }) + "\n");
  assert.equal((await raw("{nope")).error.code, -32700);
  assert.equal((await raw("[]")).error.code, -32600);
  const { tools } = (await request("tools/list")).result;
  assert.deepEqual(tools.map(({ name }: { name: string }) => name), ["preset_syntax", "read_preset", "propose_edit", "simulate_preset"]);
  assert.equal((await request("tools/call", { name: "constructor" })).error.code, -32602);

  assert.match((await call("preset_syntax", {})).text, /^CC ramps$/m);
  assert.match((await call("preset_syntax", { section: "CC ramps" })).text, /CCRamp/);

  // "Switch 3 toggles CC 22, red when on."
  const page = "[GlobalSetup]\npage_name = [Live] # keep\nledbright = [100]\n\n[key1]\nshort_dw1 = [1][PC][1][-]\n";
  const proposal = (await call("propose_edit", { text: page, changes: [
    { section: "key3", setting: "short_dw1", value: "[1][CCT][22][127]" },
    { section: "key3", setting: "keytimes", value: "[2]" },
    { section: "key3", setting: "short_dw2", value: "[1][CCT][22][127]" },
    { section: "key3", setting: "ledcolor0", value: "[0x000000]" },
    { section: "key3", setting: "ledcolor1", value: "[0xFF0000]" },
    { section: "key3", setting: "ledcolor2", value: "[0x000000]" },
    { section: "key1", setting: "short_dw1", value: "" },
  ] })).json;
  assert.equal(proposal.valid, true);
  assert.match(proposal.diff, /^-short_dw1 = \[1\]\[PC\]\[1\]\[-\]$/m);
  assert.match(proposal.diff, /^\+ledcolor1 = \[0xFF0000\]$/m);
  assert.match(proposal.text, /page_name = \[Live\] # keep/);

  const steps = (await call("simulate_preset", { text: proposal.text, steps: [{ switch: "3" }, { switch: "3" }, { receive: "B0 16 7F" }, { wait: 50 }] })).json;
  assert.deepEqual(steps[0].sent, ["CC 22 · value 127 · Ch 1 (B0 16 7F)"]);
  assert.equal(steps[0].rings["3"], "#ff0000 #ff0000 #ff0000");
  assert.deepEqual(steps[1].sent, ["CC 22 · value 0 · Ch 1 (B0 16 00)"]);
  assert.equal(steps[1].rings["3"], "#000000 #000000 #000000");

  const preset = (await call("read_preset", { text: proposal.text })).json;
  assert.equal(preset.globalsetup.page_name, "Live");
  assert.deepEqual(Object.keys(preset.switches), ["3"]);
  assert.equal(preset.switches["3"].gestures.short_dw1.commands, "[1][CCT][22][127]");

  const invalid = (await call("propose_edit", { text: page, changes: [{ section: "key3", setting: "keytimes", value: "[11]" }] })).json;
  assert.equal(invalid.valid, false);
  assert.equal(invalid.diagnostics.length, 1);
  for (const change of [{ section: "key9", setting: "keytimes", value: "[1]" }, { section: "key1", setting: "a = b", value: "[1]" },
    { section: "key1", setting: "keytimes", value: "[1]\n[key2]" }, { section: "key1", setting: "keytimes", value: "1" }]) {
    assert.equal((await call("propose_edit", { text: page, changes: [change] })).error, true, JSON.stringify(change));
  }
  assert.equal((await call("read_preset", {})).error, true);
  assert.equal((await call("simulate_preset", { text: page, model: "one", steps: [{ switch: "E" }] })).error, true);
  assert.equal((await call("simulate_preset", { text: page, model: "nope", steps: [] })).error, true);
} finally {
  server.stdin.end();
}
console.log("Preset MCP server checked.");
