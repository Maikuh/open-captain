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
  const noFileAccess = () => { throw new Error("The validator has no file access."); };
  const bytes = Uint8Array.from(atob(captainValidatorWasm), (char) => char.charCodeAt(0));
  const { instance } = await WebAssembly.instantiate(bytes, {
    editor: {
      diagnostic(line, code, address, length) {
        const setting = length ? decoder.decode(new Uint8Array(memory.buffer, address, length)) : "";
        diagnostics.push({ line, setting, message: messages[code], warning: code === 1 });
      },
    },
    // libc snprintf uses an in-memory stream. The unused OS file paths are disabled.
    wasi_snapshot_preview1: { fd_write: noFileAccess, fd_seek: noFileAccess, fd_close: noFileAccess },
  });
  const { memory, input_address, input_capacity, validate_page } = instance.exports;
  return function validate(text) {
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
    return { valid, diagnostics };
  };
})().catch(() => null);
