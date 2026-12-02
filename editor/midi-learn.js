"use strict";

const learnDialog = byId("learn-dialog");
const learnInput = byId("learn-input");
const learnListen = byId("learn-listen");
const learnConnect = byId("learn-connect");
const learnStatus = byId("learn-status");
const learnPreview = byId("learn-preview");
const learnAppend = byId("learn-append");
const learnReplace = byId("learn-replace");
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

function clearLearnPreview(session) {
  session.learned = "";
  learnPreview.hidden = true;
  learnAppend.disabled = true;
  learnReplace.hidden = true;
}

function refreshLearnInputs(session) {
  const ports = connectedPorts(session.access.inputs);
  const lost = session.capture && !ports.includes(session.capture.port);
  if (lost) stopLearnCapture(session);
  const previous = learnInput.value || preferredLearnInput;
  const selected = ports.find((port) => port.id === previous) ?? (!previous && ports.length === 1 ? ports[0] : null);
  learnInput.replaceChildren(new Option(ports.length ? "Select a MIDI input" : "No MIDI inputs", ""),
    ...ports.map((port) => new Option(portName(port), port.id)));
  learnInput.value = selected?.id ?? "";
  learnInput.disabled = !ports.length;
  learnListen.disabled = !selected;
  learnListen.textContent = session.capture ? "Stop listening" : session.learned ? "Listen again" : "Listen";
  if (lost) reportLearn("The selected MIDI input disconnected. Reconnect it or choose another input.", true);
  else if (!session.capture && !session.learned) {
    reportLearn(selected ? "Choose Listen, then send a CC, Program Change, or Note." : ports.length ?
      "Choose the input that will send the message." : "Connect a MIDI controller or enable a virtual MIDI port.");
  }
}

async function connectLearn(session) {
  learnConnect.hidden = true;
  reportLearn("Waiting for browser MIDI permission…");
  try {
    const access = await navigator.requestMIDIAccess({ sysex: false });
    if (!learnIsOpen(session)) return;
    session.access = access;
    access.addEventListener("statechange", session.refresh);
    refreshLearnInputs(session);
  } catch {
    if (!learnIsOpen(session)) return;
    learnConnect.hidden = false;
    reportLearn("MIDI access failed. Allow MIDI in your browser and retry.", true);
  }
}

async function listenForMidi(session, port) {
  clearLearnPreview(session);
  const capture = { port, started: false, receive: ({ data }) => {
    if (!learnIsOpen(session) || session.capture !== capture) return;
    const command = presetCommandForMidi(data);
    if (!command) return;

    session.learned = command;
    stopLearnCapture(session);
    refreshLearnInputs(session);
    byId("learn-message").textContent = describeMidi(data) + " · " + hexBytes(data);
    byId("learn-command").textContent = command;
    learnPreview.hidden = false;
    learnAppend.disabled = false;
    learnReplace.hidden = !commands.value.trim();
    reportLearn((data[0] & 0xf0) === 0x80 ? "Open Captain sends this Note Off as Note On with velocity 0." :
      "Review the command below before applying it.");
  } };
  session.capture = capture;
  preferredLearnInput = port.id;
  learnListen.textContent = "Stop listening";
  reportLearn("Opening " + portName(port) + "…");
  try {
    const closing = closingLearnPorts.get(port);
    if (closing) await closing;
    if (!learnIsOpen(session) || session.capture !== capture) return;
    capture.started = true;
    await port.open();
    if (!learnIsOpen(session) || session.capture !== capture) return;
    port.addEventListener("midimessage", capture.receive);
    reportLearn("Listening on " + portName(port) + ". Send a CC, Program Change, or Note.");
  } catch {
    if (!learnIsOpen(session) || session.capture !== capture) return;
    stopLearnCapture(session);
    refreshLearnInputs(session);
    reportLearn("Could not open " + portName(port) + ". Try again or choose another input.", true);
  }
}

byId("learn-midi").addEventListener("click", () => {
  releaseLearnSession();
  const session = { access: null, capture: null, refresh: () => {
    if (learnIsOpen(session)) refreshLearnInputs(session);
  } };
  learnSession = session;
  clearLearnPreview(session);
  const existing = commands.value.trim();
  byId("learn-existing").textContent = existing;
  byId("learn-current").hidden = !existing;
  byId("learn-target").textContent = [pageLabel(activeSlot), "Switch " + selectedKey,
    gesture.selectedOptions[0].textContent, "Step " + cycleStep.value].join(" · ");
  learnConnect.hidden = true;
  learnInput.replaceChildren(new Option("Select a MIDI input", ""));
  learnInput.disabled = learnListen.disabled = true;
  learnListen.textContent = "Listen";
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
  stopLearnCapture(learnSession);
  clearLearnPreview(learnSession);
  refreshLearnInputs(learnSession);
});

learnListen.addEventListener("click", () => {
  const session = learnSession;
  if (session.capture) {
    stopLearnCapture(session);
    refreshLearnInputs(session);
    return;
  }
  const port = session.access.inputs.get(learnInput.value);
  if (port?.state === "connected") void listenForMidi(session, port);
});

function applyLearnedCommand(replace) {
  const command = learnSession?.learned;
  if (!command) return;
  commands.value = [replace ? "" : commands.value.trim(), command].filter(Boolean).join(" ");
  commitCommands();
  setStatus((replace ? "Replaced commands" : "Added a command") + " for switch " + selectedKey + ".");
  learnDialog.close();
}

learnAppend.addEventListener("click", () => applyLearnedCommand(false));
learnReplace.addEventListener("click", () => applyLearnedCommand(true));
learnDialog.addEventListener("close", () => {
  if (!learnDialog.open) releaseLearnSession();
});
