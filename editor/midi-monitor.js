"use strict";

function mountMidiMonitor(root, hash) {
  const byId = (id) => root.querySelector("#" + id);
  const connect = byId("midi-connect");
  const disconnect = byId("midi-disconnect");
  const includeSysEx = byId("midi-sysex");
  const inputSelect = byId("midi-input");
  const outputSelect = byId("midi-output");
  const clockFilter = byId("midi-clock");
  const pause = byId("midi-pause");
  const status = byId("midi-status");
  const sendStatus = byId("midi-send-status");
  const sendHelp = byId("midi-send-help");
  const sendButton = byId("midi-send-button");
  const ledOff = byId("midi-led-off");
  const form = byId("midi-send");
  const kind = byId("midi-kind");
  const hex = byId("midi-hex");
  const footswitch = byId("midi-switch");
  const eventSelect = byId("midi-event");
  const controlChannel = byId("midi-control-channel");
  const color = byId("midi-color");
  const log = byId("midi-log");
  const scroll = byId("midi-scroll");
  const logLimit = 250;
  const rawPreviewLimit = 256;
  const portsUsedForOutput = new Set();
  const records = [];
  let model = captainModels.current();
  let logFrame = null;
  let access = null;
  let activeInput = null;
  let preferredInput = "";
  let preferredOutput = "";
  let knownPorts = new Map();
  let paused = false;
  let sending = false;

  function updateStatus(element, message, error = false) {
    if (element.textContent !== message) element.textContent = message;
    element.toggleAttribute("data-error", error);
  }

  function showLog() {
    logFrame = null;
    const follow = scroll.scrollHeight - scroll.clientHeight - scroll.scrollTop < 12;
    const batch = document.createDocumentFragment();
    for (const { time, direction, name, detail, raw, state } of records) {
      const row = document.createElement("li");
      row.className = "midi-row";
      row.dataset.kind = state;
      const timestamp = document.createElement("span");
      timestamp.className = "midi-time";
      timestamp.textContent = (time / 1000).toFixed(3) + " s";
      const message = document.createElement("div");
      message.className = "midi-detail";
      const tag = document.createElement("span");
      tag.className = "midi-direction";
      tag.textContent = direction;
      const port = document.createElement("span");
      port.className = "midi-port";
      port.textContent = name;
      message.append(tag, detail, port);
      row.append(timestamp, message);
      if (raw) {
        const bytes = document.createElement("code");
        bytes.className = "midi-bytes";
        bytes.textContent = raw;
        row.append(bytes);
      }
      batch.append(row);
    }
    log.append(batch);
    while (log.children.length > logLimit) log.firstElementChild.remove();
    records.length = 0;
    byId("midi-empty").hidden = Boolean(log.children.length);
    if (follow) scroll.scrollTop = scroll.scrollHeight;
  }

  function record(entry) {
    records.push(entry);
    if (records.length > logLimit) records.shift();
    if (logFrame === null) logFrame = requestAnimationFrame(showLog);
  }

  function recordMidi(direction, port, bytes, time) {
    const raw = hexBytes(bytes.subarray(0, rawPreviewLimit));
    const remainder = bytes.length > rawPreviewLimit ? " … +" + (bytes.length - rawPreviewLimit) + " bytes" : "";
    const detail = describeMidi(bytes, (key) => captainModels.label(model, key));
    record({ time, direction, name: portName(port), detail, raw: raw + remainder, state: "message" });
  }

  function receive(event) {
    const { data, timeStamp } = event;
    if (paused || !data?.length) return;
    if (!clockFilter.checked && (data[0] === 0xf8 || data[0] === 0xfe)) return;
    recordMidi("Received", event.currentTarget, data, timeStamp);
  }

  function stopListening() {
    if (!activeInput) return;
    const port = activeInput;
    activeInput = null;
    port.onmidimessage = null;
    port.close().catch(() => {});
  }

  function selectInput(port) {
    if (port === activeInput) return;
    stopListening();
    if (!port) return;
    activeInput = port;
    port.onmidimessage = receive;
    port.open().catch(() => {
      if (activeInput === port) updateStatus(status, "Could not open " + portName(port) + " for input.", true);
    });
  }

  function fillPortSelect(select, ports, preferred, type) {
    const placeholder = ports.length ? "Select an " + type : "No MIDI " + type + "s";
    select.replaceChildren(new Option(placeholder, ""),
      ...ports.map((port) => new Option(portName(port), port.id)));
    select.value = ports.some((port) => port.id === preferred) ? preferred : "";
    select.disabled = !ports.length;
  }

  function connectedOutput() {
    const port = access?.outputs.get(outputSelect.value);
    return port?.state === "connected" ? port : null;
  }

  function refreshSendButton() {
    const output = connectedOutput();
    const needsSysEx = kind.value === "sysex" || kind.value === "led";
    const sysExBlocked = needsSysEx && !access?.sysexEnabled;
    sendButton.disabled = sending || !output || sysExBlocked;
    ledOff.disabled = sendButton.disabled || kind.value !== "led";
    sendHelp.textContent = !output ? "Select a MIDI output to send." :
      sysExBlocked ? "Select Include SysEx and reconnect to unlock this message." : "";
    sendHelp.hidden = !sendHelp.textContent;
  }

  function updatePorts(event) {
    if (!access) return;
    const inputs = connectedPorts(access.inputs);
    const outputs = connectedPorts(access.outputs);
    const ports = new Map([...inputs, ...outputs].map((port) => [port.type + ":" + port.id, port]));
    for (const [id, port] of knownPorts) {
      if (!ports.has(id)) {
        record({ time: performance.now(), direction: "Disconnected", name: portName(port),
          detail: port.type === "input" ? "Input" : "Output", state: "disconnected" });
      }
    }
    for (const [id, port] of ports) {
      if (!knownPorts.has(id)) {
        record({ time: performance.now(), direction: "Connected", name: portName(port),
          detail: port.type === "input" ? "Input" : "Output", state: "connected" });
      }
    }
    const changed = ports.size !== knownPorts.size || [...ports.keys()].some((id) => !knownPorts.has(id));
    knownPorts = ports;
    if (changed || !event) {
      fillPortSelect(inputSelect, inputs, preferredInput, "input");
      fillPortSelect(outputSelect, outputs, preferredOutput, "output");
    }
    selectInput(inputs.find((port) => port.id === inputSelect.value) ?? null);
    const count = inputs.length + (inputs.length === 1 ? " input" : " inputs") + " · " +
      outputs.length + (outputs.length === 1 ? " output" : " outputs");
    const permission = access.sysexEnabled ? "SysEx enabled." : "SysEx off.";
    updateStatus(status, (ports.size ? "MIDI available · " + count + " · " : "No MIDI ports detected. ") + permission);
    refreshSendButton();
  }

  function releaseAccess() {
    if (access) access.onstatechange = null;
    access = null;
    stopListening();
    for (const port of portsUsedForOutput) {
      port.clear?.();
      port.close().catch(() => {});
    }
    portsUsedForOutput.clear();
  }

  const supported = window.isSecureContext && typeof navigator.requestMIDIAccess === "function";
  if (!supported) {
    connect.disabled = true;
    includeSysEx.disabled = true;
    const message = window.isSecureContext ? "Web MIDI is unavailable in this browser. Open this page in Chrome or Edge." :
      "Web MIDI needs a secure context. Open this file directly in Chrome or Edge, or use a local server on localhost.";
    updateStatus(status, message, true);
  }

  connect.addEventListener("click", async () => {
    connect.disabled = true;
    disconnect.disabled = true;
    includeSysEx.disabled = true;
    const requestedSysEx = includeSysEx.checked;
    updateStatus(status, "Waiting for browser MIDI permission…");
    try {
      const requested = await navigator.requestMIDIAccess({ sysex: requestedSysEx });
      if (requested !== access) releaseAccess();
      access = requested;
      access.onstatechange = updatePorts;
      connect.textContent = "Reconnect MIDI";
      disconnect.hidden = false;
      updatePorts();
      if (requestedSysEx && !access.sysexEnabled) {
        updateStatus(status, "MIDI access granted. SysEx permission is unavailable.", true);
      }
    } catch (error) {
      const denied = ["NotAllowedError", "SecurityError"].includes(error.name);
      const requested = requestedSysEx ? "MIDI and SysEx" : "MIDI";
      const previous = access ? " The previous connection is still active." : "";
      updateStatus(status, denied ? requested + " access was blocked. Check browser permissions and try again." + previous :
        "Could not connect to MIDI (" + error.name + ")." + previous, true);
    } finally {
      connect.disabled = false;
      disconnect.disabled = false;
      includeSysEx.disabled = false;
    }
  });

  disconnect.addEventListener("click", () => {
    releaseAccess();
    knownPorts.clear();
    fillPortSelect(inputSelect, [], "", "input");
    fillPortSelect(outputSelect, [], "", "output");
    disconnect.hidden = true;
    connect.textContent = "Connect MIDI";
    connect.focus();
    updateStatus(status, "MIDI disconnected from this tab.");
    updateStatus(sendStatus, "");
    refreshSendButton();
  });

  inputSelect.addEventListener("change", () => {
    preferredInput = inputSelect.value;
    selectInput(access?.inputs.get(preferredInput) ?? null);
  });

  outputSelect.addEventListener("change", () => {
    preferredOutput = outputSelect.value;
    updateStatus(sendStatus, "");
    refreshSendButton();
  });

  pause.addEventListener("click", () => {
    paused = !paused;
    pause.setAttribute("aria-pressed", String(paused));
  });

  byId("midi-clear").addEventListener("click", () => {
    if (logFrame !== null) cancelAnimationFrame(logFrame);
    logFrame = null;
    records.length = 0;
    log.replaceChildren();
    byId("midi-empty").hidden = false;
  });

  function updateComposer() {
    const usesChannel = kind.value === "cc" || kind.value === "pc";
    const controlChange = kind.value === "cc";
    const tempo = kind.value === "tempo";
    const switchEvent = kind.value === "switch" || tempo;
    const led = kind.value === "led";
    const visibility = [
      ["midi-channel-fields", usesChannel],
      ["midi-sysex-fields", kind.value === "sysex"],
      ["midi-display-fields", kind.value === "display"],
      ["midi-target-fields", led || switchEvent],
      ["midi-event-fields", switchEvent],
      ["midi-tempo-fields", tempo],
    ];
    for (const [id, visible] of visibility) {
      byId(id).hidden = !visible;
      byId(id).disabled = !visible;
    }
    byId("midi-number-label").textContent = controlChange ? "CC number" : "Program number";
    byId("midi-value-field").hidden = !controlChange;
    byId("midi-value").disabled = !controlChange;
    byId("midi-control-channel-field").hidden = !switchEvent;
    controlChannel.disabled = !switchEvent;
    byId("midi-color-field").hidden = !led;
    color.disabled = !led;
    byId("midi-led-help").hidden = !led;
    for (const option of eventSelect.options) option.disabled = tempo && !["1", "3"].includes(option.value);
    if (eventSelect.selectedOptions[0]?.disabled) eventSelect.value = "1";
    ledOff.hidden = !led;
    sendButton.textContent = tempo ? "Send two taps" : led ? "Send color" : "Send";
    clearHexError();
    updateStatus(sendStatus, "");
    refreshSendButton();
  }

  function clearHexError() {
    hex.setCustomValidity("");
    if (hex.hasAttribute("aria-invalid")) {
      hex.removeAttribute("aria-invalid");
      hex.setAttribute("aria-describedby", "midi-hex-help");
      updateStatus(sendStatus, "");
    }
  }

  function composeMessage(turnOff) {
    switch (kind.value) {
      case "display":
        return displayTextMessage(byId("midi-display-channel").valueAsNumber, byId("midi-display-text").value);
      case "sysex":
        return readSysEx(hex.value);
      case "led":
        return ledTestMessage(footswitch.value, turnOff ? "#000000" : color.value);
      case "switch":
      case "tempo":
        return switchEventMessage(controlChannel.valueAsNumber, footswitch.value, Number(eventSelect.value));
      default:
        return channelMessage(kind.value, byId("midi-channel").valueAsNumber,
          byId("midi-number").valueAsNumber, byId("midi-value").valueAsNumber);
    }
  }

  hex.addEventListener("input", clearHexError);
  kind.addEventListener("change", updateComposer);
  form.addEventListener("submit", async (event) => {
    event.preventDefault();
    if (sendButton.disabled) return;
    let bytes, interval = 0;
    try {
      bytes = new Uint8Array(composeMessage(event.submitter === ledOff));
      if (kind.value === "tempo") interval = tapInterval(byId("midi-bpm").valueAsNumber);
    } catch (error) {
      updateStatus(sendStatus, error.message, true);
      if (kind.value === "sysex") {
        hex.setCustomValidity(error.message);
        hex.setAttribute("aria-invalid", "true");
        hex.setAttribute("aria-describedby", "midi-hex-help midi-send-status");
        hex.reportValidity();
      }
      return;
    }

    const output = connectedOutput();
    if (!output) return;
    const sendingAccess = access;
    const sendingModel = model;
    const displayText = kind.value === "display";
    const switchTest = ["led", "switch", "tempo"].includes(kind.value);
    sending = true;
    refreshSendButton();
    try {
      portsUsedForOutput.add(output);
      await output.open();
      if (access !== sendingAccess || connectedOutput() !== output) {
        updateStatus(sendStatus, "The selected output changed. Choose a port and try again.", true);
        return;
      }
      if (switchTest && model !== sendingModel) {
        updateStatus(sendStatus, "The Captain model changed. Send the test again.", true);
        return;
      }
      const start = performance.now();
      output.send(bytes, start);
      if (displayText) record({ time: start, direction: "Sent", name: portName(output),
        detail: "Host display text", raw: hexBytes(bytes), state: "message" });
      else recordMidi("Sent", output, bytes, start);
      if (interval) {
        output.send(bytes, start + interval);
        recordMidi("Queued", output, bytes, start);
        updateStatus(sendStatus, "Queued two taps " + interval + " ms apart. Check BPM on the pedal.");
      } else updateStatus(sendStatus, "Sent to " + portName(output) + ".");
    } catch (error) {
      updateStatus(sendStatus, "Could not send to " + portName(output) + " (" + error.name + ").", true);
    } finally {
      sending = false;
      refreshSendButton();
    }
  });

  const test = new URLSearchParams(hash.slice(1));
  const testSwitch = test.get("switch");
  const legacyModel = testSwitch?.length === 1 && midiSwitches.includes(testSwitch) ? "10s" : null;
  captainModels.select(test.get("model") ?? legacyModel);
  captainModels.bind(byId("monitor-model"), (next) => {
    model = next;
    const key = footswitch.value;
    footswitch.replaceChildren(...model.keys.map((name) => new Option(captainModels.label(model, name), name)));
    footswitch.value = model.keys.includes(key) ? key : "1";
    updateStatus(sendStatus, "");
  });
  if (["led", "switch", "tempo"].includes(test.get("mode"))) kind.value = test.get("mode");
  if (model.keys.includes(testSwitch)) footswitch.value = testSwitch;
  const testChannel = Number(test.get("channel"));
  if (Number.isInteger(testChannel) && testChannel >= 1 && testChannel <= 16) controlChannel.value = testChannel;
  if (["1", "2", "3", "4"].includes(test.get("event"))) eventSelect.value = test.get("event");
  const testColor = test.get("color");
  if (/^[0-9a-f]{6}$/i.test(testColor)) color.value = "#" + testColor;
  updateComposer();
}
