import { captainModels, type DeviceModel } from "../lib/models.ts";
import { gestureLabels, type Gesture } from "../lib/page-model.ts";
import type { PageLink, ValidationResult } from "../lib/validator.ts";
import { fileName } from "./editor-state.svelte.ts";

export interface LinkRow {
  origin: string;
  message: string;
  warning: boolean;
  slot: number;
  link: PageLink;
}

export interface LinkReport {
  summary: string;
  rows: LinkRow[];
  /** Results beyond the listed rows. */
  more: number;
  warnings: number;
}

/** Gestures by the firmware's McEvent number. */
export const eventGestures: readonly Gesture[] = ["short_dw", "long", "short_up", "long_up", "double"];
const rowLimit = 80;

function plural(count: number, one: string, many: string) {
  return count + (count === 1 ? one : many);
}

export function linkReport(results: Map<number, ValidationResult>, model: DeviceModel,
  pageLabel: (slot: number) => string): LinkReport {
  const broken: LinkRow[] = [];
  const resolved: LinkRow[] = [];
  let unavailable = 0;
  const invalid = [...results].filter(([, result]) => !result.valid).map(([slot]) => slot);
  for (const [slot, { links = [] }] of results) {
    for (const link of links) {
      const key = captainModels.keyOrder[link.key];
      if (!model.keys.includes(key)) {
        unavailable += 1;
        continue;
      }
      const gesture = gestureLabels[eventGestures[link.event]];
      const origin = [fileName(slot), captainModels.label(model, key), gesture, "Step " + link.step].join(" · ");
      const { target, missing } = link;
      if (target === null) {
        const message = missing === null ? "No other open page to navigate to." : fileName(missing) + " is missing.";
        broken.push({ origin, message, warning: true, slot, link });
      } else if (invalid.includes(target)) {
        broken.push({ origin, message: fileName(target) + " has firmware errors.", warning: true, slot, link });
      } else {
        const message = target === slot ? "Stays on " + pageLabel(target) : "→ " + pageLabel(target);
        resolved.push({ origin, message, warning: false, slot, link });
      }
    }
  }
  const count = resolved.length + broken.length;
  const summary = [
    count ? plural(count, " link checked.", " links checked.") : "No page links found.",
    broken.length ? plural(broken.length, " needs attention.", " need attention.") : "",
    invalid.length ? "Skipped pages with firmware errors." : "",
    unavailable ? "Skipped links on switches unavailable on " + model.name + "." : "",
  ].filter(Boolean).join(" ");
  const rows = [...broken, ...resolved].slice(0, rowLimit);
  return { summary, rows, more: count - rows.length, warnings: broken.length };
}
