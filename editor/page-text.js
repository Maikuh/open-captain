"use strict";

// Locates setting lines for in-place edits. The editor renders from the firmware's
// page model instead; tests/test_editor_validator.cjs checks the two agree.
const captainPageText = (() => {
  function parse(text) {
    const lines = text.split("\n");
    const properties = new Map();
    const sections = new Map([["globalsetup", 0]]);
    let section = "globalsetup";
    for (const [index, line] of lines.entries()) {
      const content = line.trim();
      if (!content || /^(?:#|;|\/\/)/.test(content)) continue;
      if (content.startsWith("[")) {
        const header = /^\[([^\]]+)\]/.exec(content);
        section = header ? header[1].toLowerCase() : "";
        sections.set(section, index + 1);
        continue;
      }
      const setting = /^([^=]+?)\s*=\s*(.*)$/.exec(content);
      if (!setting) continue;
      const id = section + "/" + setting[1].toLowerCase();
      const pieces = /^((?:\[[^\]]*\]\s*)*)(.*)$/.exec(setting[2]);
      const entry = { index, key: setting[1], tokens: pieces[1].trim(), tail: pieces[2] };
      if (!properties.has(id)) properties.set(id, []);
      properties.get(id).push(entry);
    }
    return { lines, properties, sections };
  }

  return { parse };
})();
