export interface DeviceModel {
  id: string;
  name: string;
  rows: string[];
  /** Switch that opens the menu on models without a rotary encoder. */
  menuKey?: string;
  /** Switch that goes back in the encoder menu, when it is not E. */
  backKey?: string;
  /** Display names for switches the device labels differently, such as KEY0. */
  labels?: Record<string, string>;
  keys: string[];
  /** Three-digit LCD instead of the color screen. */
  segmented: boolean;
  /** The encoder is the only menu control (McMenuControls MC_MENU_ENCODER_ONLY). */
  encoderOnly?: boolean;
}

export const captainModels = (() => {
  // Slots follow the firmware's switch indices, including gaps on smaller models.
  const keyOrder = "12345ABCDE";
  const segmentLabels = { 1: "KEY0", 2: "KEY1" };
  const jackLabels = { 1: "CH1 tip", 2: "CH1 ring", 3: "CH2 tip", 4: "CH2 ring" };
  const models: DeviceModel[] = [
    { id: "10s", name: "10s (Gold, Blue, STD)", rows: ["12345", "ABCDE"] },
    { id: "lite8", name: "Lite 8", rows: ["1234", "ABCD"], backKey: "D" },
    { id: "mini6", name: "Mini 6", rows: ["123", "ABC"], menuKey: "B" },
    { id: "nano4", name: "Nano 4", rows: ["12", "AB"], menuKey: "B" },
    { id: "duo", name: "Duo", rows: ["2", "1"], menuKey: "1", labels: segmentLabels, segmented: true },
    { id: "one", name: "One", rows: ["1"], menuKey: "1", labels: segmentLabels, segmented: true },
    { id: "expsw", name: "EXP/SW", rows: ["12", "34"], labels: jackLabels, encoderOnly: true },
  ].map((model) => ({ segmented: false, ...model, keys: [...model.rows.join("")] }));
  const storageKey = "open-captain-device-model";
  const listeners = new Set<(model: DeviceModel) => void>();
  const find = (id: string | null) => models.find((model) => model.id === id);
  let selected = models[0];
  if (typeof window !== "undefined") {
    try { selected = find(window.localStorage.getItem(storageKey)) ?? selected; } catch {}
  }

  function select(id: string | null) {
    const model = find(id);
    if (!model || selected === model) return;
    selected = model;
    if (typeof window !== "undefined") {
      try { window.localStorage.setItem(storageKey, model.id); } catch {}
    }
    for (const listener of listeners) listener(selected);
  }

  /** Calls `listener` with the selected model now and on every change; returns an unsubscribe. */
  function subscribe(listener: (model: DeviceModel) => void) {
    listeners.add(listener);
    listener(selected);
    return () => { listeners.delete(listener); };
  }

  function label(model: DeviceModel, key: string) {
    return model.labels?.[key] ?? key;
  }

  function unavailableKeys(model: DeviceModel, sections: Map<string, number>) {
    const missing: { key: string; line: number }[] = [];
    for (const [section, line] of sections) {
      const key = /^key([1-5a-e])$/.exec(section)?.[1].toUpperCase();
      if (key && !model.keys.includes(key)) missing.push({ key, line });
    }
    return missing;
  }

  function starter(model: DeviceModel) {
    const lines = [
      "[GlobalSetup]", "page_name = [" + model.name + " Starter]",
      "externalmidicontrol = [on]", "externalmidicontrolch = [16]",
    ];
    if (!model.menuKey) lines.push("encoder_press = [page_picker]");
    for (const key of model.keys) {
      const program = keyOrder.indexOf(key);
      lines.push("", "[key" + key + "]", "ledmode = [select]",
        "ledcolor0 = [0x14263A]", "ledcolor1 = [0x287BFF]",
        "short_up1_name = [Program " + program + "]", "short_up1 = [1][PC][" + program + "][-]");
      if (key === model.menuKey) lines.push("long1_name = [Menu]", "long1 = [menu]");
    }
    return lines.join("\n") + "\n";
  }

  return { keyOrder, models, subscribe, select, label, unavailableKeys, starter, current: () => selected };
})();

/** The switch mask, menu controls (McMenuControls), and back key that the firmware simulator needs for a model. */
export function simulatorLayout(model: DeviceModel) {
  const bit = (key: string) => 1 << captainModels.keyOrder.indexOf(key);
  return {
    mask: model.keys.reduce((value, key) => value | bit(key), 0),
    // Encoder, four-switch, tap-and-hold, encoder only.
    menuControls: model.encoderOnly ? 3 : model.segmented ? 2 : model.menuKey ? 1 : 0,
    backKey: model.backKey ? bit(model.backKey) : 0,
  };
}
