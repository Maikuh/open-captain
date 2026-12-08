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

  return { parse };
})();
