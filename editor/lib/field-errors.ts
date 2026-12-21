/** The firmware keeps names in 32-byte buffers. */
const maxNameBytes = 31;

export function nameError(name: string) {
  return new TextEncoder().encode(name).length > maxNameBytes
    ? "This name is too long for the pedal. Accented letters and symbols count as two or more characters." : "";
}

export function pageLoadCcError(value: string) {
  const text = value.trim();
  if (!text || /^\[off\]$/i.test(text)) return "";
  const fields = /^\[\s*(\w+)\s*\]\s*\[\s*(\w+)\s*\]\s*\[\s*(\w+)\s*\]$/.exec(text)?.slice(1).map(Number);
  const inRange = fields?.every((field, index) =>
    Number.isInteger(field) && field >= (index ? 0 : 1) && field <= (index ? 127 : 16));
  return inRange ? "" : "Enter [channel][CC][value] with channel 1–16 and CC and value 0–127.";
}
