"use strict";

const captainValidator = (async () => {
  // Codes follow McParseIssue in include/captain/config.h.
  const messages = [
    "", "Unknown setting. The firmware ignores it.",
    "Invalid setting value. Check the brackets and allowed values.",
    "Invalid command. Check the command name, arguments, and brackets.",
    "Page capacity exceeded. Reduce commands or stored data on this page.",
    "Unclosed section header. Add the closing bracket.",
    "Missing equals sign. Use setting = [value].",
    "Line exceeds the firmware's 2,047-byte limit.",
    "Remove the null byte from this line.",
    "The parser could not read this line.",
  ];
  const encoder = new TextEncoder();
  const decoder = new TextDecoder();
  let diagnostics;
  let links;
  let simulation;
  const noFileAccess = () => { throw new Error("The validator has no file access."); };
  const bytes = Uint8Array.from(atob(captainValidatorWasm), (char) => char.charCodeAt(0));
  const { instance } = await WebAssembly.instantiate(bytes, {
    editor: {
      diagnostic(line, code, address, length) {
        const setting = length ? decoder.decode(new Uint8Array(memory.buffer, address, length)) : "";
        diagnostics.push({ line, setting, message: messages[code], warning: code === 1 });
      },
      page_link(key, step, event, target, missing) {
        // MC_NO_PAGE is 255. Targets and missing direct slots are mutually exclusive.
        links.push({ key, step, event, target: target === 255 ? null : target,
          missing: missing === 255 ? null : missing });
      },
      simulation_has_page(slot) {
        return simulation.pages.has(slot);
      },
      simulation_page(slot) {
        const content = simulation.pages.get(slot);
        if (!content || content.length > input_capacity()) return input_capacity() + 1;
        new Uint8Array(memory.buffer, input_address(), content.length).set(content);
        return content.length;
      },
      simulation_midi(port, address, length) {
        simulation.midi(port, new Uint8Array(memory.buffer, address, length));
      },
      simulation_view(slot, name, programMode, program, action, midi, leds, held, bpm, menu, pageError,
        group, offset, theme) {
        simulation.view({ slot, name: readText(name), program: programMode ? program : null,
          action: readText(action), midi: readText(midi), leds: new Uint32Array(memory.buffer, leds, 30),
          held, bpm, menu, pageError, group, offset, theme });
      },
    },
    // libc snprintf uses an in-memory stream. The unused OS file paths are disabled.
    wasi_snapshot_preview1: { fd_write: noFileAccess, fd_seek: noFileAccess, fd_close: noFileAccess },
  });
  const { memory, input_address, input_capacity, slots_address, validate_page, check_page_links,
    simulate_start, simulate_advance, simulate_gesture, simulate_receive } = instance.exports;
  function readText(address) {
    const bytes = new Uint8Array(memory.buffer, address, 32);
    return decoder.decode(bytes.subarray(0, bytes.indexOf(0)));
  }

  function validate(text, current, inventory) {
    const content = encoder.encode(text);
    if (content.length > input_capacity()) {
      return {
        valid: false,
        diagnostics: [{ message: "A page must fit on the 512 KiB setup drive." }],
      };
    }
    new Uint8Array(memory.buffer, input_address(), content.length).set(content);
    diagnostics = [];
    const valid = Boolean(validate_page(content.length));
    const result = { valid, diagnostics };
    if (valid && inventory) {
      const slots = new Uint8Array(memory.buffer, slots_address(), 100);
      slots.fill(0);
      for (const number of inventory) slots[number] = 1;
      links = [];
      check_page_links(current);
      result.links = links;
    }
    return result;
  }

  validate.simulate = (slot, pages, activeKeys, menuControls, midi, view) => {
    simulation = { pages: new Map(Array.from(pages, ([slot, text]) => [slot, encoder.encode(text)])), midi, view };
    simulate_start(slot, activeKeys, menuControls);
    return {
      gesture: simulate_gesture,
      advance: simulate_advance,
      receive(bytes) {
        if (bytes.length > 64) throw new RangeError("Send one MIDI message of up to 64 bytes.");
        new Uint8Array(memory.buffer, input_address(), bytes.length).set(bytes);
        simulate_receive(bytes.length);
      },
    };
  };
  return validate;
})().catch(() => null);
