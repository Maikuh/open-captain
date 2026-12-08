const limit = 50;
// Keystrokes closer together than this undo as one edit.
const typingPause = 750;

/** Undo and redo stacks of editor snapshots. */
export class EditHistory<Snapshot> {
  canUndo = $state(false);
  canRedo = $state(false);

  #undo: Snapshot[] = [];
  #redo: Snapshot[] = [];
  #typingAt: number | undefined;

  /** Records the state before an edit. Typing within a pause extends the previous record. */
  record(before: Snapshot, typing = false) {
    const now = performance.now();
    if (!typing || this.#typingAt === undefined || now - this.#typingAt > typingPause) {
      this.#undo.push(before);
      if (this.#undo.length > limit) this.#undo.shift();
    }
    this.#typingAt = typing ? now : undefined;
    this.#redo.length = 0;
    this.#sync();
  }

  /** Ends the current typing run, so the next keystroke starts a new undo step. */
  endTyping() {
    this.#typingAt = undefined;
  }

  clear() {
    this.#undo.length = this.#redo.length = 0;
    this.#typingAt = undefined;
    this.#sync();
  }

  /** Swaps `current` for the previous snapshot (or the next one when `redo`); undefined when there is none. */
  step(current: Snapshot, redo: boolean) {
    const [from, to] = redo ? [this.#redo, this.#undo] : [this.#undo, this.#redo];
    const revision = from.pop();
    if (revision !== undefined) to.push(current);
    this.#sync();
    return revision;
  }

  #sync() {
    this.canUndo = this.#undo.length > 0;
    this.canRedo = this.#redo.length > 0;
  }
}
