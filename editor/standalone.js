"use strict";

if (document.body.classList.contains("captain-editor")) {
  mountPresetEditor(document.body);
} else if (document.body.classList.contains("captain-monitor")) {
  mountMidiMonitor(document.body, window.location.hash);
}
