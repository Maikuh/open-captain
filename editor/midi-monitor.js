import { captainModels } from "./lib/models.ts";
import { portName, connectedPorts, hexBytes, readSysEx, channelMessage, ledTestMessage, switchEventMessage, displayTextMessage, tapInterval, describeMidi, midiSwitches } from "./lib/midi-messages.ts";

export function mountMidiMonitor(root, hash) {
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
  const filterPort = byId("midi-filter-port");
  const filterChannel = byId("midi-filter-channel");
  const filterType = byId("midi-filter-type");
  const exportButton = byId("midi-export");
  const captureStatus = byId("midi-capture-status");
  const scroll = byId("midi-scroll");
  const clockIn = byId("clock-input-tempo");
  const clockTempo = byId("clock-output-bpm");
  const clockStart = byId("clock-start");
  const clockContinue = byId("clock-continue");
  const clockStop = byId("clock-stop");
  const clockStatus = byId("clock-output-status");
  const ticksPerBeat = 24;
  const outputDeadlines = new WeakMap();
  const logLimit = 250;
  const rawPreviewLimit = 256;
  const rawCaptureLimit = 8192;
  const portsUsedForOutput = new Set();
  const records = [];
  const logRows = new WeakMap();
  let model = captainModels.current();
  let logFrame = null;
  let access = null;
  let activeInput = null;
  let preferredInput = "";
  let preferredOutput = "";
  let knownPorts = new Map();
  let paused = false;
  let sending = false;
  let clockSend = null;
  let clockInputTimer, clockSampleAt, clockSampleCount = 0;

  function updateStatus(element, message, error = false) {
    if (element.textContent !== message) element.textContent = message;
    element.toggleAttribute("data-error", error);
  }

  for (let channel = 1; channel <= 16; channel++) filterChannel.add(new Option(String(channel), channel));

  function matchingRecords() {
    return records.filter(({ port, channel, type }) =>
      (!filterPort.value || filterPort.value === port) &&
      (!filterChannel.value || Number(filterChannel.value) === channel) &&
      (!filterType.value || filterType.value === type));
  }

  function showLog() {
    logFrame = null;
    const selected = filterPort.value;
    const ports = new Map(records.map(({ port, name, portType }) => [port, name + " (" + portType + ")"]));
    if (selected && !ports.has(selected)) ports.set(selected, filterPort.selectedOptions[0].textContent);
    if (filterPort.options.length !== ports.size + 1 ||
        [...ports].some(([id, name], index) => filterPort.options[index + 1]?.value !== id ||
          filterPort.options[index + 1]?.textContent !== name)) {
      filterPort.replaceChildren(new Option("All ports", ""), ...Array.from(ports, ([id, name]) => new Option(name, id)));
      filterPort.value = selected;
    }
    const follow = scroll.scrollHeight - scroll.clientHeight - scroll.scrollTop < 12;
    const top = scroll.scrollTop;
    const entries = matchingRecords();
    const rows = entries.map((entry) => {
      if (logRows.has(entry)) return logRows.get(entry);
      const { time, direction, name, detail, bytes: raw, size, state } = entry;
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
      if (raw?.length) {
        const bytes = document.createElement("code");
        bytes.className = "midi-bytes";
        bytes.textContent = hexBytes(raw.subarray(0, rawPreviewLimit)) +
          (size > rawPreviewLimit ? " … +" + (size - rawPreviewLimit) + " bytes" : "");
        row.append(bytes);
      }
      logRows.set(entry, row);
      return row;
    });
    const visible = new Set(rows);
    for (const row of [...log.children]) if (!visible.has(row)) row.remove();
    let next = log.firstElementChild;
    for (const row of rows) {
      if (row === next) next = next.nextElementSibling;
      else log.insertBefore(row, next);
    }
    const empty = byId("midi-empty");
    empty.textContent = records.length ? "No events match these filters." : "Select an input and press a footswitch to begin.";
    empty.hidden = entries.length > 0;
    exportButton.disabled = !entries.length;
    scroll.scrollTop = follow ? scroll.scrollHeight : top;
  }

  function record(entry) {
    records.push(entry);
    if (records.length > logLimit) records.shift();
    if (logFrame === null) logFrame = requestAnimationFrame(showLog);
  }

  function portDetails(port) {
    return { port: port.type + ":" + port.id, name: portName(port), portType: port.type };
  }

  function recordMidi(direction, port, bytes, time, label) {
    const status = bytes[0];
    const channel = status < 0xf0 ? (status & 15) + 1 : null;
    const type = status < 0xf0 ? ["note", "note", "pressure", "cc", "pc", "pressure", "pitch"][(status >> 4) - 8] :
      status === 0xf0 ? "sysex" : status >= 0xf8 ? "realtime" : "system";
    const detail = label ?? describeMidi(bytes, (key) => captainModels.label(model, key));
    record({ time, direction, ...portDetails(port), detail, type, channel, size: bytes.length,
      bytes: Uint8Array.from(bytes.subarray(0, rawCaptureLimit)), state: "message" });
  }

  function receive(event) {
    const { data, timeStamp } = event;
    if (data?.[0] === 0xf8) receiveClock(timeStamp);
    if (paused || !data?.length) return;
    if (!clockFilter.checked && (data[0] === 0xf8 || data[0] === 0xfe)) return;
    recordMidi("Received", event.currentTarget, data, timeStamp);
  }

  function stopListening() {
    if (!activeInput) return;
    const port = activeInput;
    activeInput = null;
    resetClockInput();
    port.onmidimessage = null;
    port.close().catch(() => {});
  }

  function selectInput(port) {
    if (port === activeInput) return;
    stopListening();
    if (!port) return;
    activeInput = port;
    resetClockInput();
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
    const needsSysEx = ["sysex", "led", "diagnostics"].includes(kind.value);
    const sysExBlocked = needsSysEx && !access?.sysexEnabled;
    sendButton.disabled = sending || !output || sysExBlocked;
    ledOff.disabled = sendButton.disabled || kind.value !== "led";
    sendHelp.textContent = !output ? "Select a MIDI output to send." :
      sysExBlocked ? "Select Include SysEx and reconnect to unlock this message." : "";
    sendHelp.hidden = !sendHelp.textContent;
    clockStart.disabled = clockContinue.disabled = !output || Boolean(clockSend?.opening);
    clockStop.disabled = !clockSend;
  }

  function resetClockInput() {
    clearTimeout(clockInputTimer);
    clockSampleAt = undefined;
    clockSampleCount = 0;
    clockIn.textContent = activeInput ? "Waiting for incoming clock." : "Select a MIDI input to measure tempo.";
  }

  function receiveClock(at) {
    clearTimeout(clockInputTimer);
    clockInputTimer = setTimeout(resetClockInput, 500);
    if (clockSampleAt === undefined) clockSampleAt = at;
    else if (++clockSampleCount === ticksPerBeat) {
      const elapsed = at - clockSampleAt;
      if (elapsed > 0) clockIn.textContent = "Incoming clock: " + (60000 / elapsed).toFixed(1) + " BPM";
      clockSampleAt = at;
      clockSampleCount = 0;
    }
  }

  function stopClock(reason = "Clock stopped.", closing = false) {
    const state = clockSend;
    if (!state) return;
    clockSend = null;
    clearTimeout(state.timer);
    if (!state.opening && state.output.state === "connected") {
      try {
        if (closing) state.output.clear();
        const at = closing ? 0 : Math.max(performance.now(), state.lastTick + 0.1);
        state.output.send([0xfc], at);
        outputDeadlines.set(state.output, at);
        recordMidi("Sent", state.output, Uint8Array.of(0xfc), at || performance.now());
      } catch {
        updateStatus(clockStatus, "Clock ended. The output could not receive MIDI Stop.", true);
        refreshSendButton();
        return;
      }
    }
    updateStatus(clockStatus, reason);
    refreshSendButton();
  }

  function scheduleClock(state) {
    if (clockSend !== state) return;
    const now = performance.now();
    state.next = Math.max(now, state.next);
    try {
      while (state.next < now + 50) {
        state.output.send([0xf8], state.next);
        state.lastTick = state.next;
        state.next += 60000 / (state.bpm * ticksPerBeat);
      }
    } catch {
      stopClock("MIDI clock output disconnected.");
      return;
    }
    state.timer = setTimeout(() => scheduleClock(state), 20);
  }

  async function startClock(transport) {
    const output = connectedOutput();
    if (!output || !clockTempo.reportValidity()) return;
    stopClock();
    const state = { output, bpm: clockTempo.valueAsNumber, opening: true };
    clockSend = state;
    refreshSendButton();
    try {
      portsUsedForOutput.add(output);
      await output.open();
      if (clockSend !== state) return;
      if (connectedOutput() !== output || document.hidden) {
        stopClock("Clock was canceled.");
        return;
      }
      const at = Math.max(performance.now(), (outputDeadlines.get(output) ?? 0) + 1);
      output.send([transport], at);
      recordMidi("Sent", output, Uint8Array.of(transport), at);
      state.opening = false;
      state.lastTick = state.next = at;
      updateStatus(clockStatus, "Sending " + state.bpm + " BPM to " + portName(output) + ".");
      scheduleClock(state);
    } catch {
      if (clockSend === state) {
        clockSend = null;
        updateStatus(clockStatus, "Could not start MIDI Clock on " + portName(output) + ".", true);
      }
    } finally {
      refreshSendButton();
    }
  }

  clockStart.addEventListener("click", () => void startClock(0xfa));
  clockContinue.addEventListener("click", () => void startClock(0xfb));
  clockStop.addEventListener("click", () => stopClock());
  clockTempo.addEventListener("change", () => {
    if (!clockSend || !clockTempo.checkValidity()) return;
    clockSend.bpm = clockTempo.valueAsNumber;
    updateStatus(clockStatus, "Sending " + clockSend.bpm + " BPM to " + portName(clockSend.output) + ".");
  });
  document.addEventListener("visibilitychange", () => {
    if (document.hidden) stopClock("Clock stopped when the tab became hidden.");
  });

  function updatePorts(event) {
    if (!access) return;
    const inputs = connectedPorts(access.inputs);
    const outputs = connectedPorts(access.outputs);
    const ports = new Map([...inputs, ...outputs].map((port) => [port.type + ":" + port.id, port]));
    for (const [id, port] of knownPorts) {
      if (!ports.has(id)) {
        record({ time: performance.now(), direction: "Disconnected", ...portDetails(port),
          detail: port.type === "input" ? "Input" : "Output", type: "connection", state: "disconnected" });
      }
    }
    for (const [id, port] of ports) {
      if (!knownPorts.has(id)) {
        record({ time: performance.now(), direction: "Connected", ...portDetails(port),
          detail: port.type === "input" ? "Input" : "Output", type: "connection", state: "connected" });
      }
    }
    const changed = ports.size !== knownPorts.size || [...ports.keys()].some((id) => !knownPorts.has(id));
    knownPorts = ports;
    if (changed || !event) {
      fillPortSelect(inputSelect, inputs, preferredInput, "input");
      fillPortSelect(outputSelect, outputs, preferredOutput, "output");
    }
    selectInput(inputs.find((port) => port.id === inputSelect.value) ?? null);
    if (clockSend && connectedOutput() !== clockSend.output) stopClock("Clock output disconnected.");
    const count = inputs.length + (inputs.length === 1 ? " input" : " inputs") + " · " +
      outputs.length + (outputs.length === 1 ? " output" : " outputs");
    const permission = access.sysexEnabled ? "SysEx enabled." : "SysEx off.";
    updateStatus(status, (ports.size ? "MIDI available · " + count + " · " : "No MIDI ports detected. ") + permission);
    refreshSendButton();
  }

  function releaseAccess() {
    stopClock("Clock disconnected.", true);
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
    stopClock("Clock stopped after changing the output.");
    preferredOutput = outputSelect.value;
    updateStatus(sendStatus, "");
    refreshSendButton();
  });

  pause.addEventListener("click", () => {
    paused = !paused;
    pause.setAttribute("aria-pressed", String(paused));
  });

  function refreshLog() {
    if (logFrame !== null) cancelAnimationFrame(logFrame);
    showLog();
  }

  for (const filter of [filterPort, filterChannel, filterType]) {
    filter.addEventListener("change", () => {
      refreshLog();
      captureStatus.textContent = matchingRecords().length + " matching events.";
    });
  }

  exportButton.addEventListener("click", () => {
    const entries = matchingRecords().map(({ time, direction, name, portType, type, channel, detail, bytes, size }) => ({
      timeMs: time, direction, port: name, portType, type, channel: channel ?? null, detail,
      hex: bytes ? hexBytes(bytes) : null, byteCount: size ?? 0, truncated: Boolean(bytes && size > bytes.length),
    }));
    if (!entries.length) return;
    const file = new Blob([JSON.stringify({ timeOrigin: new Date(performance.timeOrigin).toISOString(),
      events: entries }, null, 2)], { type: "application/json" });
    const url = URL.createObjectURL(file);
    const link = document.createElement("a");
    link.href = url;
    link.download = "open-captain-midi.json";
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1500);
    captureStatus.textContent = "Exported " + entries.length + " events.";
  });

  byId("midi-clear").addEventListener("click", () => {
    records.length = 0;
    filterPort.value = "";
    refreshLog();
    captureStatus.textContent = "Activity cleared.";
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
    sendButton.textContent = tempo ? "Send two taps" : led ? "Send color" :
      kind.value === "diagnostics" ? "Request diagnostics" : "Send";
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
      case "diagnostics":
        return [0xf0, 0x7d, 0x4f, 0x43, 1, 0xf7];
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
      recordMidi("Sent", output, bytes, start, displayText ? "Host display text" : undefined);
      if (interval) {
        output.send(bytes, start + interval);
        recordMidi("Queued", output, bytes, start + interval);
        updateStatus(sendStatus, "Queued two taps " + interval + " ms apart. Check BPM on the pedal.");
      } else updateStatus(sendStatus, "Sent to " + portName(output) + ".");
    } catch (error) {
      updateStatus(sendStatus, "Could not send to " + portName(output) + " (" + error.name + ").", true);
    } finally {
      sending = false;
      refreshSendButton();
    }
  });

  function applyTest(hash) {
    const test = new URLSearchParams(hash.slice(1));
    const testSwitch = test.get("switch");
    const legacyModel = testSwitch?.length === 1 && midiSwitches.includes(testSwitch) ? "10s" : null;
    captainModels.select(test.get("model") ?? legacyModel);
    if (["led", "switch", "tempo"].includes(test.get("mode"))) kind.value = test.get("mode");
    if (model.keys.includes(testSwitch)) footswitch.value = testSwitch;
    const testChannel = Number(test.get("channel"));
    if (Number.isInteger(testChannel) && testChannel >= 1 && testChannel <= 16) controlChannel.value = testChannel;
    if (["1", "2", "3", "4"].includes(test.get("event"))) eventSelect.value = test.get("event");
    const testColor = test.get("color");
    if (/^[0-9a-f]{6}$/i.test(testColor)) color.value = "#" + testColor;
    updateComposer();
  }

  captainModels.bind(byId("monitor-model"), (next) => {
    model = next;
    const key = footswitch.value;
    footswitch.replaceChildren(...model.keys.map((name) => new Option(captainModels.label(model, name), name)));
    footswitch.value = model.keys.includes(key) ? key : "1";
    updateStatus(sendStatus, "");
  });
  applyTest(hash);
  window.addEventListener("hashchange", () => applyTest(window.location.hash));
  return { applyTest };
}
