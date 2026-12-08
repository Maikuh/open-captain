import { portName, connectedPorts, hexBytes, presetCommandForMidi, describeMidi, maxSysExBytes } from "./lib/midi-messages.ts";

export function mountMidiLearn(editor) {
  const {
    byId, source, gesture, cycleStep, commands, readPage, propertyText, switchSection,
    actionSetting, commitCommands, setStatus, pageLabel,
  } = editor;

  const learnDialog = byId("learn-dialog");
  const learnInput = byId("learn-input");
  const learnListen = byId("learn-listen");
  const learnSysEx = byId("learn-sysex");
  const learnConnect = byId("learn-connect");
  const learnStatus = byId("learn-status");
  const learnCount = byId("learn-count");
  const learnPreview = byId("learn-preview");
  const learnMessages = byId("learn-messages");
  const learnAppend = byId("learn-append");
  const learnReplace = byId("learn-replace");
  const maxLearnMessages = 32;
  const maxPresetLineBytes = 2047;
  const closingLearnPorts = new WeakMap();
  let learnSession = null;
  let preferredLearnInput = "";

  function reportLearn(message, error = false) {
    learnStatus.textContent = message;
    learnStatus.toggleAttribute("data-error", error);
  }

  function learnIsOpen(session) {
    return learnDialog.open && learnSession === session;
  }

  function stopLearnCapture(session) {
    if (!session.capture) return;
    const { port, receive, started } = session.capture;
    session.capture = null;
    port.removeEventListener("midimessage", receive);
    if (started) closingLearnPorts.set(port, port.close().catch(() => {}));
  }

  function releaseLearnSession() {
    if (!learnSession) return;
    stopLearnCapture(learnSession);
    learnSession.access?.removeEventListener("statechange", learnSession.refresh);
    learnSession = null;
  }

  function syncLearnControls(session) {
    const recording = Boolean(session.capture);
    const available = session.access && !session.connecting;
    const count = session.messages.length;
    const review = !recording && count > 0;
    learnInput.disabled = !available || recording || learnInput.options.length < 2;
    learnListen.disabled = !available || !learnInput.value || (!recording && count >= maxLearnMessages);
    learnListen.textContent = recording ? "Stop capture" : count ? "Capture more" : "Start capture";
    learnSysEx.disabled = !available || recording;
    learnPreview.hidden = !review;
    learnAppend.disabled = !review;
    learnReplace.hidden = !review || !session.existing;
  }

  function showLearnCount(session) {
    const count = session.messages.length;
    const skipped = session.skippedSysEx;
    learnCount.hidden = !session.capture && !count && !skipped;
    learnCount.textContent = count + (count === 1 ? " message captured" : " messages captured") +
      (skipped ? " · " + skipped + " SysEx skipped (invalid or over " + maxSysExBytes + " bytes)" : "");
  }

  function renderLearnReview(session) {
    learnMessages.replaceChildren(...session.messages.map(({ description, hex }, index) => {
      const item = document.createElement("li");
      const row = document.createElement("div");
      row.className = "learn-message-row";
      const detail = document.createElement("div");
      const bytes = document.createElement("code");
      bytes.textContent = hex;
      detail.append(description, bytes);
      const remove = document.createElement("button");
      remove.type = "button";
      remove.textContent = "Remove";
      remove.setAttribute("aria-label", "Remove message " + (index + 1));
      remove.addEventListener("click", () => {
        session.messages.splice(index, 1);
        renderLearnReview(session);
        const neighbor = learnMessages.children[Math.min(index, session.messages.length - 1)];
        (neighbor?.querySelector("button") ?? (learnListen.disabled ? byId("learn-cancel") : learnListen)).focus();
        reportLearn("Removed message " + (index + 1) + ".");
      });
      row.append(detail, remove);
      item.append(row);
      return item;
    }));
    showLearnCount(session);
    syncLearnControls(session);
  }

  function finishLearnCapture(session, message) {
    stopLearnCapture(session);
    renderLearnReview(session);
    reportLearn(message ?? (session.messages.length ? "Review the messages before applying." :
      "No supported messages captured."));
  }

  function refreshLearnInputs(session) {
    const ports = connectedPorts(session.access.inputs);
    const lost = session.capture && !ports.includes(session.capture.port);
    const previous = learnInput.value || preferredLearnInput;
    const selected = ports.find((port) => port.id === previous) ?? (!previous && ports.length === 1 ? ports[0] : null);
    learnInput.replaceChildren(new Option(ports.length ? "Select a MIDI input" : "No MIDI inputs", ""),
      ...ports.map((port) => new Option(portName(port), port.id)));
    learnInput.value = selected?.id ?? "";
    if (lost) {
      stopLearnCapture(session);
      renderLearnReview(session);
      reportLearn("The selected MIDI input disconnected." + (session.messages.length ? " Review the messages captured so far." : ""), true);
      return;
    }
    syncLearnControls(session);
    if (!session.capture && !session.messages.length) {
      reportLearn(selected ? "Start capture, then send MIDI from the selected input." : ports.length ?
        "Choose the input that will send the message." : "Connect a MIDI controller or enable a virtual MIDI port.");
    }
  }

  async function connectLearn(session, includeSysEx = false) {
    session.connecting = true;
    syncLearnControls(session);
    learnConnect.hidden = true;
    reportLearn(includeSysEx ? "Waiting for browser SysEx permission…" : "Waiting for browser MIDI permission…");
    let error;
    try {
      const access = await navigator.requestMIDIAccess({ sysex: includeSysEx });
      if (!learnIsOpen(session)) return;
      if (includeSysEx && !access.sysexEnabled) throw new Error("SysEx access unavailable.");
      session.access?.removeEventListener("statechange", session.refresh);
      session.access = access;
      access.addEventListener("statechange", session.refresh);
    } catch {
      if (!learnIsOpen(session)) return;
      if (includeSysEx) {
        learnSysEx.checked = false;
        error = "SysEx access was not granted. You can still capture other MIDI messages.";
      } else {
        learnConnect.hidden = false;
        error = "MIDI access failed. Allow MIDI in your browser and retry.";
      }
    }
    session.connecting = false;
    if (session.access) refreshLearnInputs(session);
    else syncLearnControls(session);
    if (error) reportLearn(error, true);
    else if (includeSysEx) reportLearn("SysEx capture enabled.");
  }

  async function listenForMidi(session, port) {
    const includeSysEx = learnSysEx.checked && session.access.sysexEnabled;
    const capture = { port, started: false, receive: ({ data }) => {
      if (!learnIsOpen(session) || session.capture !== capture) return;
      let command;
      try {
        command = presetCommandForMidi(data, includeSysEx);
      } catch {
        session.skippedSysEx += 1;
        showLearnCount(session);
        return;
      }
      if (!command) return;
      const noteOff = (data[0] & 0xf0) === 0x80;
      const description = describeMidi(data) + (noteOff ? " · Plays at velocity 0" : "");
      session.messages.push({ command, description, hex: hexBytes(data) });
      showLearnCount(session);
      if (session.messages.length === maxLearnMessages) {
        const moveFocus = document.activeElement === learnListen;
        finishLearnCapture(session, "Capture reached " + maxLearnMessages + " messages. Review them or remove one to capture more.");
        if (moveFocus) learnMessages.querySelector("button").focus();
      }
    } };
    session.capture = capture;
    preferredLearnInput = port.id;
    syncLearnControls(session);
    showLearnCount(session);
    reportLearn("Opening " + portName(port) + "…");
    try {
      const closing = closingLearnPorts.get(port);
      if (closing) await closing;
      if (!learnIsOpen(session) || session.capture !== capture) return;
      capture.started = true;
      await port.open();
      if (!learnIsOpen(session) || session.capture !== capture) return;
      port.addEventListener("midimessage", capture.receive);
      reportLearn("Capturing from " + portName(port) + ". Stop capture to review and apply.");
    } catch {
      if (!learnIsOpen(session) || session.capture !== capture) return;
      stopLearnCapture(session);
      refreshLearnInputs(session);
      renderLearnReview(session);
      reportLearn("Could not open " + portName(port) + ". Try again or choose another input.", true);
    }
  }

  byId("learn-midi").addEventListener("click", () => {
    releaseLearnSession();
    const session = { access: null, capture: null, messages: [], skippedSysEx: 0, existing: commands.value.trim(), refresh: () => {
      if (learnIsOpen(session) && !session.connecting) refreshLearnInputs(session);
    } };
    learnSession = session;
    byId("learn-existing").textContent = session.existing;
    byId("learn-current").hidden = !session.existing;
    byId("learn-target").textContent = [pageLabel(editor.activeSlot), "Switch " + editor.selectedSwitchLabel,
      gesture.selectedOptions[0].textContent, "Step " + cycleStep.value].join(" · ");
    learnConnect.hidden = true;
    learnInput.replaceChildren(new Option("Select a MIDI input", ""));
    learnSysEx.checked = false;
    renderLearnReview(session);
    learnDialog.showModal();
    if (window.isSecureContext && typeof navigator.requestMIDIAccess === "function") {
      void connectLearn(session);
    } else {
      reportLearn("Web MIDI is unavailable here. Open the editor directly in Chrome or Edge, or enter commands manually.", true);
    }
  });

  learnConnect.addEventListener("click", () => { void connectLearn(learnSession); });

  learnInput.addEventListener("change", () => {
    preferredLearnInput = learnInput.value;
    refreshLearnInputs(learnSession);
  });

  learnSysEx.addEventListener("change", () => {
    const session = learnSession;
    if (learnSysEx.checked && !session.access.sysexEnabled) void connectLearn(session, true);
    else reportLearn(learnSysEx.checked ? "SysEx capture enabled." : "SysEx capture off.");
  });

  learnListen.addEventListener("click", () => {
    const session = learnSession;
    if (session.capture) {
      finishLearnCapture(session);
      return;
    }
    const port = session.access.inputs.get(learnInput.value);
    if (port?.state === "connected") void listenForMidi(session, port);
  });

  function applyLearnedSequence(replace) {
    const session = learnSession;
    if (!session || session.capture || !session.messages.length) return;
    const sequence = session.messages.map(({ command }) => command).join(" ");
    const value = [replace ? "" : session.existing, sequence].filter(Boolean).join(" ");
    const section = switchSection();
    const setting = actionSetting();
    const page = readPage(propertyText(source.value, section, setting, value, true));
    const line = page.properties.get(section + "/" + setting).at(-1).index;
    if (new TextEncoder().encode(page.lines[line]).length > maxPresetLineBytes) {
      reportLearn("This command list exceeds the firmware’s 2,047-byte line limit. Remove some captured messages or use a shorter list.", true);
      return;
    }
    commands.value = value;
    commitCommands();
    setStatus((replace ? "Replaced commands" : "Appended MIDI messages") + " for switch " + editor.selectedSwitchLabel + ".");
    learnDialog.close();
  }

  learnAppend.addEventListener("click", () => applyLearnedSequence(false));
  learnReplace.addEventListener("click", () => applyLearnedSequence(true));
  learnDialog.addEventListener("close", () => {
    if (!learnDialog.open) releaseLearnSession();
  });
}
