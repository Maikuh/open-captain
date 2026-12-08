import { captainModels, type DeviceModel } from "../lib/models.ts";
import { emptyPageModel, keyModel, type Gesture } from "../lib/page-model.ts";
import type { PageModel, Validator } from "../lib/validator.ts";

/** The open page and selection that the editor's panels render from. */
export class EditorState {
  // The stored model is only known in the browser; the editor sets it once mounted.
  model = $state.raw<DeviceModel>(captainModels.models[0]);
  /** Null until the firmware WebAssembly loads; views show defaults until then. */
  firmware = $state.raw<Validator | null>(null);
  /** Configuration text of the active page. */
  text = $state("");
  activeSlot = $state(0);
  selectedKey = $state("1");
  gesture = $state<Gesture>("short_dw");
  /** Cycle step the user picked; `currentStep` clamps it to the switch's cycle length. */
  step = $state(1);

  page = $derived(this.#parse(this.text));
  selectedLabel = $derived(captainModels.label(this.model, this.selectedKey));
  stepCount = $derived(keyModel(this.page, this.selectedKey).steps);
  currentStep = $derived(Math.min(this.step, this.stepCount));
  actionSetting = $derived(this.gesture + this.currentStep);

  selectSwitch(key: string) {
    this.selectedKey = key;
    this.step = 1;
  }

  #other: { text: string; firmware: Validator | null; page: PageModel } | undefined;

  /** The firmware's model of `text`, which may be another page than the active one. */
  read(text: string) {
    if (text === this.text) return this.page;
    if (this.#other?.text !== text || this.#other.firmware !== this.firmware) {
      this.#other = { text, firmware: this.firmware, page: this.#parse(text) };
    }
    return this.#other.page;
  }

  #parse(text: string) {
    return this.firmware?.read(text) ?? emptyPageModel();
  }
}
