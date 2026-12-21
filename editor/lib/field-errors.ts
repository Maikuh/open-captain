/** The firmware keeps names in 32-byte buffers. */
const maxNameBytes = 31;

export function nameError(name: string) {
  return new TextEncoder().encode(name).length > maxNameBytes
    ? "This name is too long for the pedal. Accented letters and symbols count as two or more characters." : "";
}

/** Checks an extra feedback source, which is one on/off message. */
export function feedbackSourceError(value: string) {
  const text = value.trim();
  if (!text || /^\[off\]$/i.test(text)) return "";
  const match = /^\[\s*(cc|pc)\s*\]((?:\s*\[\s*\d+\s*\])+)$/i.exec(text);
  const [channel, ...values] = Array.from(match?.[2].matchAll(/\d+/g) ?? [], ([digits]) => Number(digits));
  const isCc = match?.[1].toLowerCase() === "cc";
  const valid = match && channel >= 1 && channel <= 16 && values.length === (isCc ? 3 : 1) &&
    values.every((field) => field <= 127) && (!isCc || values[1] !== values[2]);
  return valid ? "" : "Enter [CC][channel][number][off value][on value] or [PC][channel][program].";
}

/** Checks a bracketed [channel][CC]… list, where `names` describes the fields. */
function channelFieldsError(value: string, names: string[]) {
  const text = value.trim();
  if (!text || /^\[off\]$/i.test(text)) return "";
  const list = /^(?:\[\s*\w+\s*\]\s*)+$/.test(text) ? Array.from(text.matchAll(/\w+/g), ([field]) => Number(field)) : [];
  const inRange = list.length === names.length && list.every((field, index) =>
    Number.isInteger(field) && field >= (index ? 0 : 1) && field <= (index ? 127 : 16));
  return inRange ? "" : "Enter " + names.map((name) => "[" + name + "]").join("") + " with channel 1–16 and the rest 0–127.";
}

export function pageLoadCcError(value: string) {
  return channelFieldsError(value, ["channel", "CC", "value"]);
}

export function pageSelectCcError(value: string) {
  return channelFieldsError(value, ["channel", "first CC"]);
}
