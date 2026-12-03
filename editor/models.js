"use strict";

const captainModels = (() => {
  // Slots follow the firmware's switch indices, including gaps on smaller models.
  const keyOrder = "12345ABCDE";
  const segmentLabels = { 1: "KEY0", 2: "KEY1" };
  const models = [
    { id: "10s", name: "10s (Gold, Blue, STD)", rows: ["12345", "ABCDE"] },
    { id: "mini6", name: "Mini 6", rows: ["123", "ABC"], menuKey: "B" },
    { id: "nano4", name: "Nano 4", rows: ["12", "AB"], menuKey: "B" },
    { id: "duo", name: "Duo", rows: ["2", "1"], menuKey: "1", labels: segmentLabels },
    { id: "one", name: "One", rows: ["1"], menuKey: "1", labels: segmentLabels },
  ].map((model) => ({
    ...model, keys: [...model.rows.join("")], segmented: Boolean(model.labels),
  }));
  const storageKey = "open-captain-device-model";
  const listeners = new Set();
  const find = (id) => models.find((model) => model.id === id);
  let selected = models[0];
  if (typeof window !== "undefined") {
    try { selected = find(window.localStorage.getItem(storageKey)) ?? selected; } catch {}
  }

  function select(id) {
    const model = find(id);
    if (!model || selected === model) return;
    selected = model;
    if (typeof window !== "undefined") {
      try { window.localStorage.setItem(storageKey, id); } catch {}
    }
    for (const listener of listeners) listener(selected);
  }

  function bind(field, render) {
    field.replaceChildren(...models.map(({ id, name }) => new Option(name, id)));
    field.addEventListener("change", () => select(field.value));
    const update = (model) => {
      field.value = model.id;
      render(model);
    };
    listeners.add(update);
    update(selected);
  }

  function label(model, key) {
    return model.labels?.[key] ?? key;
  }

  function unavailableKeys(model, sections) {
    const missing = [];
    for (const [section, line] of sections) {
      const key = /^key([1-5a-e])$/.exec(section)?.[1].toUpperCase();
      if (key && !model.keys.includes(key)) missing.push({ key, line });
    }
    return missing;
  }

  function starter(model) {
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

  return { keyOrder, bind, select, label, unavailableKeys, starter, current: () => selected };
})();
