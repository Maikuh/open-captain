export interface PageTextEntry {
  /** Zero-based line index. */
  index: number;
  key: string;
  /** The bracketed values, as written. */
  tokens: string;
  /** Text after the bracketed values. */
  tail: string;
}

export interface PageText {
  lines: string[];
  /** Entries keyed by "section/setting", in file order. */
  properties: Map<string, PageTextEntry[]>;
  /** One-based header line per lowercase section name. */
  sections: Map<string, number>;
}

// Locates setting lines for in-place edits. The editor renders from the firmware's
// page model instead; tests/test_editor_parity.ts checks the two agree.
export const captainPageText = (() => {
  function parse(text: string): PageText {
    const lines = text.split("\n");
    const properties = new Map<string, PageTextEntry[]>();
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
      const pieces = /^((?:\[[^\]]*\]\s*)*)(.*)$/.exec(setting[2])!;
      const entry = { index, key: setting[1], tokens: pieces[1].trim(), tail: pieces[2] };
      if (!properties.has(id)) properties.set(id, []);
      properties.get(id)!.push(entry);
    }
    return { lines, properties, sections };
  }

  const comment = /^(?:#|;|\/\/)/;

  /** `text` with `section/name` set to `value`; `list` also blanks earlier lines of the same setting. */
  function withProperty(text: string, section: string, name: string, value: string, list = false) {
    const page = parse(text);
    const entries = page.properties.get(section + "/" + name) ?? [];
    const last = entries.at(-1);
    if (last) {
      if (list) {
        for (const entry of entries.slice(0, -1)) page.lines[entry.index] = comment.test(entry.tail) ? entry.tail : "";
      }
      page.lines[last.index] = last.key + " = " + value + (comment.test(last.tail) ? " " + last.tail : "");
    } else if (value) {
      const index = page.sections.get(section);
      const setting = name + " = " + value;
      if (index !== undefined) page.lines.splice(index, 0, setting);
      else {
        if (page.lines.at(-1) !== "") page.lines.push("");
        page.lines.push("[key" + section.at(-1)!.toUpperCase() + "]", setting, "");
      }
    }
    return page.lines.join("\n");
  }

  /** The line `section/name` ends up on, or undefined when it is absent. */
  function propertyLine(text: string, section: string, name: string) {
    const page = parse(text);
    const entry = page.properties.get(section + "/" + name)?.at(-1);
    return entry && page.lines[entry.index];
  }

  return { parse, withProperty, propertyLine };
})();
